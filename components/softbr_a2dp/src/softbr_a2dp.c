/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* Additional permission under AGPL section 7: see ADDITIONAL-PERMISSION.md */
/*
 * Public API (softbr_a2dp.h) over the Classic host (third_party/softbr/p4_bt_classic, bt_classic.h) and the chip's
 * radio port (port/<chip>, softbr_port.h).
 */
#include "softbr_a2dp.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sdkconfig.h"
#include "bt_classic.h"
#include "btc_eir.h"
#include "btc_lmp.h"
#include "btc_lowpass.h"
#include "btc_player.h"
#include "sbc_enc.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "sbr_store.h"
#include "softbr_features.h"
#include "softbr_internal.h"
#include "softbr_port.h"

#ifndef SOFTBR_A2DP_EVT_STACK
#define SOFTBR_A2DP_EVT_STACK 3072 /* the event task runs the application's callback */
#endif

static const char *TAG = "softbr_a2dp";

static bool s_up;
static bool s_port_up;
static bool s_store_up;

#if SOFTBR_WITH_SOURCE
typedef struct {
    softbr_a2dp_event_cb_t cb;
    void *ctx;
} event_cb_t;

static bool s_host_up;
static portMUX_TYPE s_cb_mux = portMUX_INITIALIZER_UNLOCKED;
static event_cb_t s_cb;
static SemaphoreHandle_t s_cb_mtx;
static StaticSemaphore_t s_cb_mtx_buf;
static TaskHandle_t s_evt_task;
#endif

softbr_role_t softbr_role;
bool softbr_role_up;

/* Either role is up: what does not depend on the role works. */
bool softbr_host_up(void)
{
    return s_up || softbr_role_up;
}

#if SOFTBR_WITH_SOURCE
#if SOFTBR_WITH_SCAN
static void to_dev(const bt_classic_device_t *in, softbr_a2dp_device_t *out)
{
    memcpy(out->addr, in->addr, sizeof(out->addr));
    out->class_of_device = in->class_of_device;
    out->clock_offset = in->clock_offset;
    out->page_scan_rep = in->page_scan_rep;
    out->rssi = in->rssi;
    out->is_audio_sink = in->is_audio_sink;
    out->services = in->services;
    memcpy(out->name, in->name, sizeof(out->name));
    out->name[sizeof(out->name) - 1] = '\0';
}
#endif

static void from_dev(const softbr_a2dp_device_t *in, bt_classic_device_t *out)
{
    memset(out, 0, sizeof(*out));
    memcpy(out->addr, in->addr, sizeof(out->addr));
    out->class_of_device = in->class_of_device;
    out->clock_offset = in->clock_offset;
    out->page_scan_rep = in->page_scan_rep;
    out->rssi = in->rssi;
    out->is_audio_sink = in->is_audio_sink;
    out->services = in->services;
    memcpy(out->name, in->name, sizeof(out->name));
}

static softbr_a2dp_state_t map_state(bt_classic_link_state_t s)
{
    switch (s) {
    case BT_CLASSIC_SCANNING: return SOFTBR_A2DP_SCANNING;
    case BT_CLASSIC_CONNECTING: return SOFTBR_A2DP_CONNECTING;
    case BT_CLASSIC_PAIRING: return SOFTBR_A2DP_PAIRING;
    case BT_CLASSIC_CONFIGURING: return SOFTBR_A2DP_CONFIGURING;
    case BT_CLASSIC_READY: return SOFTBR_A2DP_CONNECTED;
    case BT_CLASSIC_STREAMING: return SOFTBR_A2DP_STREAMING;
    default: return SOFTBR_A2DP_IDLE;
    }
}

static uint8_t vol_to_host(uint8_t v)
{
    return v >= 127u ? 255u : (uint8_t)((v * 255u + 63u) / 127u);
}

static uint8_t vol_from_host(uint8_t v)
{
    return (uint8_t)((v * 127u + 127u) / 255u);
}

static void deliver_event(softbr_a2dp_event_t event, uint32_t arg)
{
    xSemaphoreTake(s_cb_mtx, portMAX_DELAY);
    event_cb_t cur;
    portENTER_CRITICAL(&s_cb_mux);
    cur = s_cb;
    portEXIT_CRITICAL(&s_cb_mux);
    if (cur.cb) {
        cur.cb(event, arg, cur.ctx);
    }
    xSemaphoreGive(s_cb_mtx);
}

/* The host has no callbacks of its own: state, keys and volume are polled here and turned into events. */
static void evt_task(void *arg)
{
    (void)arg;
    softbr_a2dp_state_t last_state = SOFTBR_A2DP_IDLE;
    uint8_t last_vol = vol_from_host(bt_classic_get_volume());
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(50));
        bt_classic_status_t st;
        bt_classic_get_status(&st);
        const softbr_a2dp_state_t now = map_state(st.state);
        if (now != last_state) {
            last_state = now;
            deliver_event(SOFTBR_A2DP_EVT_STATE, now);
        }
        bt_classic_media_cmd_t key;
        while (SOFTBR_WITH_AVRCP != 0 && (key = bt_classic_take_media_command()) != BTC_MEDIA_CMD_NONE) {
            const uint32_t k = (uint32_t)key;
            if (BTC_MEDIA_CMD_IS_MODE(key)) {
                deliver_event(SOFTBR_A2DP_EVT_PLAYER_MODE, ((((k >> 3) & 3u) + 1u) << 8) | (k & 7u));
            } else if (BTC_MEDIA_CMD_IS_BATTERY(key)) {
                deliver_event(SOFTBR_A2DP_EVT_BATTERY, k & 0x1Fu);
            } else {
                deliver_event(SOFTBR_A2DP_EVT_MEDIA_KEY, k); /* same numbering as softbr_a2dp_key_t */
            }
        }
        const uint8_t vol = vol_from_host(bt_classic_get_volume());
        if (vol != last_vol) {
            last_vol = vol;
            deliver_event(SOFTBR_A2DP_EVT_VOLUME, vol);
        }
    }
}
#endif /* SOFTBR_WITH_SOURCE */

esp_err_t softbr_lower_start(bool store_bonds, bool *bonds)
{
    *bonds = false;
    store_bonds = SOFTBR_WITH_BONDS != 0 && store_bonds;
    /* esp_phy reads calibration data from NVS when CONFIG_ESP_PHY_CALIBRATION_AND_DATA_STORAGE is enabled;
     * initialize NVS if needed for PHY or bonds, but never erase it. */
#if CONFIG_ESP_PHY_CALIBRATION_AND_DATA_STORAGE
    const bool need_nvs = true;
#else
    const bool need_nvs = store_bonds;
#endif
    bool nvs_ready = false;
    if (need_nvs) {
        esp_err_t err = nvs_flash_init();
        if (err == ESP_OK) {
            nvs_ready = true;
        } else if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
            ESP_LOGW(TAG, "NVS not usable (%s); continuing without erasing (bonds in RAM only)",
                     esp_err_to_name(err));
        } else {
            return err;
        }
    }

    SOFTBR_HEAP("init");
    if (!s_port_up) {
        esp_err_t err = softbr_port_start();
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "radio port %s did not start: %s", softbr_port_name(), esp_err_to_name(err));
            return err;
        }
        s_port_up = true;
    }

    if (store_bonds && nvs_ready && !s_store_up) {
        esp_err_t err = sbr_store_init();
        if (err != ESP_OK) {
            return err;
        }
        s_store_up = true;
        SOFTBR_HEAP("bond store");
    }
    *bonds = store_bonds && s_store_up;
    return ESP_OK;
}

#if SOFTBR_WITH_SOURCE
esp_err_t softbr_a2dp_init(const softbr_a2dp_config_t *cfg)
{
    if (s_up || softbr_role == SOFTBR_ROLE_SINK || softbr_role == SOFTBR_ROLE_VOICE) {
        return ESP_ERR_INVALID_STATE;
    }
    softbr_a2dp_config_t def = SOFTBR_A2DP_CONFIG_DEFAULT();
    if (!cfg) {
        cfg = &def;
    }

    bool bonds = false;
    esp_err_t err = softbr_lower_start(cfg->store_bonds, &bonds);
    if (err != ESP_OK) {
        return err;
    }

    if (!s_host_up) {
        bt_classic_config_t bc = BT_CLASSIC_CONFIG_DEFAULT();
        bc.device_name = cfg->device_name ? cfg->device_name : "BareTooth";
        bc.legacy_pin = cfg->legacy_pin ? cfg->legacy_pin : "0000";
        bc.sbc_bitpool = cfg->sbc_bitpool ? cfg->sbc_bitpool : 35u;
        bc.prefer_44k1 = cfg->prefer_44k1;
        if (SOFTBR_WITH_BONDS != 0 && bonds) {
            bc.kv = sbr_store_kv();
        }
        softbr_role = SOFTBR_ROLE_SOURCE;
        err = bt_classic_init(&bc);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Classic host did not start: %s", esp_err_to_name(err));
            return err;
        }
        s_host_up = true;
        SOFTBR_HEAP("host");
    }

    if (!bt_classic_c6_supported()) {
        ESP_LOGE(TAG, "Soft-BR did not answer the host's ping (port %s)", softbr_port_name());
        return ESP_ERR_NOT_SUPPORTED;
    }

    if (!s_cb_mtx) {
        s_cb_mtx = xSemaphoreCreateMutexStatic(&s_cb_mtx_buf);
    }
    if (xTaskCreate(evt_task, "softbr_a2dp", SOFTBR_A2DP_EVT_STACK, NULL, 5, &s_evt_task) != pdPASS) {
        s_evt_task = NULL;
        return ESP_ERR_NO_MEM;
    }
    s_up = true;
    ESP_LOGI(TAG, "up: port %s", softbr_port_name());
    return ESP_OK;
}

#endif /* SOFTBR_WITH_SOURCE */

const char *softbr_a2dp_backend(void)
{
    return softbr_port_name();
}

#if SOFTBR_WITH_SOURCE
void softbr_a2dp_set_event_cb(softbr_a2dp_event_cb_t cb, void *ctx)
{
    portENTER_CRITICAL(&s_cb_mux);
    s_cb.cb = cb;
    s_cb.ctx = ctx;
    portEXIT_CRITICAL(&s_cb_mux);
    SemaphoreHandle_t mtx = s_cb_mtx;
    if (mtx && xTaskGetCurrentTaskHandle() != s_evt_task) {
        xSemaphoreTake(mtx, portMAX_DELAY);
        xSemaphoreGive(mtx);
    }
}

#if SOFTBR_WITH_SCAN
int softbr_a2dp_scan(softbr_a2dp_device_t *out, int max_out, uint32_t duration_ms, bool resolve_names)
{
    if (!s_up) {
        return -1;
    }
    if (!out || max_out <= 0) {
        return -1;
    }
    bt_classic_device_t raw[16];
    if (max_out > 16) {
        max_out = 16;
    }
    const int n = bt_classic_scan(raw, max_out, duration_ms, resolve_names);
    for (int i = 0; i < n; i++) {
        to_dev(&raw[i], &out[i]);
    }
    return n;
}
#endif

#if SOFTBR_WITH_INCOMING
esp_err_t softbr_a2dp_set_scan(bool discoverable, bool connectable)
{
    return s_up ? bt_classic_set_scan(discoverable, connectable, SOFTBR_WITH_VOICE != 0 ? softbr_voice_class() : 0u)
                : ESP_ERR_INVALID_STATE;
}
#endif

esp_err_t softbr_a2dp_connect(const softbr_a2dp_device_t *dev)
{
    if (!s_up) {
        return ESP_ERR_INVALID_STATE;
    }
    if (!dev) {
        return ESP_ERR_INVALID_ARG;
    }
    bt_classic_device_t d;
    from_dev(dev, &d);
    return bt_classic_connect_device(&d);
}

esp_err_t softbr_a2dp_connect_addr(const uint8_t addr[6])
{
    if (!s_up) {
        return ESP_ERR_INVALID_STATE;
    }
    if (!addr) {
        return ESP_ERR_INVALID_ARG;
    }
    return bt_classic_connect_addr(addr, 0, 1);
}

esp_err_t softbr_a2dp_connect_last(void)
{
    return s_up ? bt_classic_connect_bonded() : ESP_ERR_INVALID_STATE;
}

#if SOFTBR_WITH_SCAN
esp_err_t softbr_a2dp_connect_nearest(uint32_t scan_ms)
{
    if (!s_up) {
        return ESP_ERR_INVALID_STATE;
    }
    bt_classic_device_t *raw = calloc(12, sizeof(*raw));
    if (!raw) {
        return ESP_ERR_NO_MEM;
    }
    const int n = bt_classic_scan(raw, 12, scan_ms, false);
    if (n >= 0 && bt_classic_cancelled()) {
        free(raw);
        return ESP_ERR_NOT_FINISHED;
    }
    int best = -1;
    for (int i = 0; i < n; i++) {
        if (raw[i].is_audio_sink && (best < 0 || raw[i].rssi > raw[best].rssi)) {
            best = i;
        }
    }
    if (best < 0) {
        free(raw);
        return ESP_ERR_NOT_FOUND;
    }
    ESP_LOGI(TAG, "connecting %s (rssi %d)", raw[best].name, raw[best].rssi);
    bt_classic_device_t chosen = raw[best];
    free(raw);
    return bt_classic_connect_device(&chosen);
}
#endif

esp_err_t softbr_a2dp_start(void)
{
    return s_up ? bt_classic_start() : ESP_ERR_INVALID_STATE;
}

esp_err_t softbr_a2dp_stop(void)
{
    return s_up ? bt_classic_stop() : ESP_ERR_INVALID_STATE;
}

esp_err_t softbr_a2dp_disconnect(void)
{
    return s_up ? bt_classic_disconnect() : ESP_ERR_INVALID_STATE;
}

esp_err_t softbr_a2dp_cancel(void)
{
    return s_up ? bt_classic_cancel() : ESP_ERR_INVALID_STATE;
}

size_t softbr_a2dp_write(const int16_t *pcm, size_t frames, uint32_t sample_rate, int channels, int timeout_ms)
{
    if (!s_up || !pcm || (channels != 1 && channels != 2)) {
        return 0;
    }
    return bt_classic_write_pcm(pcm, frames, sample_rate, channels, timeout_ms);
}

#if SOFTBR_WITH_SBC_INPUT
size_t softbr_a2dp_write_sbc(const uint8_t *sbc, size_t len, int timeout_ms)
{
    if (!s_up || !sbc) {
        return 0;
    }
    return bt_classic_write_sbc(sbc, len, timeout_ms);
}

size_t softbr_a2dp_sbc_frame_info(const uint8_t hdr[4], uint32_t *sample_rate, uint32_t *samples)
{
    if (!hdr) {
        return 0;
    }
    /* sbc_parse_header reads only the header; the length it is given is what it checks the frame against. */
    sbc_params_t p;
    const uint16_t len = sbc_parse_header(hdr, SIZE_MAX, &p);
    if (len == 0u) {
        return 0;
    }
    if (sample_rate) {
        *sample_rate = sbc_sample_rate_hz(p.freq);
    }
    if (samples) {
        *samples = sbc_pcm_samples_per_frame(&p);
    }
    return len;
}
#endif

#if SOFTBR_WITH_AAC
esp_err_t softbr_a2dp_use_aac(uint32_t sample_rate, uint8_t channels, uint32_t peak_bitrate)
{
    if (!s_up) {
        return ESP_ERR_INVALID_STATE;
    }
    const esp_err_t err = bt_classic_set_codec(BT_CLASSIC_CODEC_AAC, sample_rate, channels, peak_bitrate);
    ESP_LOGI(TAG, "AAC at %lu Hz, %u channel(s): %s", (unsigned long)sample_rate, (unsigned)channels,
             esp_err_to_name(err));
    return err;
}

esp_err_t softbr_a2dp_use_sbc(void)
{
    return s_up ? bt_classic_set_codec(BT_CLASSIC_CODEC_SBC, 0, 0, 0) : ESP_ERR_INVALID_STATE;
}

bool softbr_a2dp_write_aac(const uint8_t *unit, size_t len, int timeout_ms)
{
    return s_up && bt_classic_write_aac(unit, len, timeout_ms);
}

void softbr_a2dp_aac_flush(void)
{
    if (s_up) {
        bt_classic_aac_flush();
    }
}

bool softbr_a2dp_aac_drain(int timeout_ms)
{
    return s_up && bt_classic_aac_drain(timeout_ms);
}

esp_err_t softbr_a2dp_aac_info(softbr_a2dp_aac_info_t *out)
{
    if (!out) {
        return ESP_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));
    if (!s_up) {
        return ESP_ERR_INVALID_STATE;
    }
    bt_classic_aac_info_t in;
    bt_classic_aac_info(&in);
    out->sink_aac = in.sink_aac;
    out->asked = in.asked;
    memcpy(out->caps, in.caps, sizeof(out->caps));
    out->active = in.active;
    memcpy(out->cfg, in.cfg, sizeof(out->cfg));
    out->sample_rate = in.sample_rate;
    out->channels = in.channels;
    out->units_sent = in.units_sent;
    out->units_lost = in.units_lost;
    out->units_split = in.units_split;
    out->largest_unit = in.largest_unit;
    out->fill_units = in.fill_units;
    return ESP_OK;
}

uint32_t softbr_a2dp_aac_link_load(uint32_t avg_bitrate, uint32_t sample_rate)
{
    return bt_classic_aac_link_load_x10(avg_bitrate, sample_rate);
}
#endif

struct softbr_a2dp_sbc_encoder {
    sbc_enc_t enc;
};

softbr_a2dp_sbc_encoder_t *softbr_a2dp_sbc_encoder_new(uint32_t sample_rate, uint8_t bitpool)
{
    if (bitpool < 2u || bitpool > 250u || (sample_rate != 44100u && sample_rate != 32000u)) {
        return NULL;
    }
    softbr_a2dp_sbc_encoder_t *e = malloc(sizeof(*e));
    if (!e) {
        return NULL;
    }
    const sbc_params_t p = {
        .freq = sample_rate == 32000u ? SBC_FREQ_32000 : SBC_FREQ_44100, .blocks = 16u, .mode = SBC_MODE_JOINT_STEREO,
        .alloc = SBC_ALLOC_LOUDNESS,
        .subbands = 8u, .bitpool = bitpool,
    };
    sbc_enc_init(&e->enc, &p);
    return e;
}

void softbr_a2dp_sbc_encoder_free(softbr_a2dp_sbc_encoder_t *enc)
{
    free(enc);
}

size_t softbr_a2dp_sbc_encoder_frame_bytes(const softbr_a2dp_sbc_encoder_t *enc)
{
    return enc ? sbc_frame_length(&enc->enc.params) : 0u;
}

size_t softbr_a2dp_sbc_encode(softbr_a2dp_sbc_encoder_t *enc, const int16_t *pcm, int channels, uint8_t *out,
                              size_t cap)
{
    if (!enc || !pcm || !out || channels < 1 || channels > 2 || cap < sbc_frame_length(&enc->enc.params)) {
        return 0;
    }
    return sbc_encode_frame(&enc->enc, pcm, channels, out, cap);
}

_Static_assert(SOFTBR_A2DP_LOWPASS_TAPS == BTC_LOWPASS_TAPS, "one filter");
_Static_assert(SOFTBR_A2DP_SERVICE_SINK == BTC_EIR_SVC_AUDIO_SINK && SOFTBR_A2DP_SERVICE_SOURCE == BTC_EIR_SVC_AUDIO_SOURCE &&
               SOFTBR_A2DP_SERVICE_HEADSET == BTC_EIR_SVC_HEADSET && SOFTBR_A2DP_SERVICE_GATEWAY == BTC_EIR_SVC_GATEWAY,
               "one set of services");

void softbr_a2dp_lowpass_reset(softbr_a2dp_lowpass_t *lp)
{
    if (lp) {
        btc_lowpass_reset(lp->hist, &lp->pos);
    }
}

void softbr_a2dp_lowpass(softbr_a2dp_lowpass_t *lp, int16_t *l, int16_t *r)
{
    if (lp && l && r) {
        btc_lowpass_step(lp->hist, &lp->pos, l, r);
    }
}

#if SOFTBR_WITH_32K
void softbr_a2dp_set_sample_rate(uint32_t hz)
{
    bt_classic_set_prefer_32k(hz == 32000u);
}
#endif

esp_err_t softbr_a2dp_set_volume(uint8_t volume)
{
    if (!s_up) {
        return ESP_ERR_INVALID_STATE;
    }
    return bt_classic_set_volume(vol_to_host(volume > 127u ? 127u : volume));
}

#if SOFTBR_WITH_TRACK_INFO
static esp_err_t player(esp_err_t err)
{
    if (err == ESP_OK) {
        btc_host_player_changed();
    }
    return err;
}

esp_err_t softbr_a2dp_set_track(const softbr_a2dp_track_t *t)
{
    return player(t ? btc_player_track(t->title, t->artist, t->album, t->genre, t->track, t->tracks, t->duration_ms, t->uid)
                    : btc_player_no_track());
}

#if SOFTBR_WITH_COVER_ART
esp_err_t softbr_a2dp_set_cover(const void *jpeg, size_t len, uint16_t width, uint16_t height)
{
    const uint8_t *p = jpeg;
    if (len == 0) {
        return btc_host_cover(NULL, 0, 0, 0);
    }
    if (!p || len < 4 || len > UINT32_MAX || p[0] != 0xFF || p[1] != 0xD8 || width == 0 || height == 0) {
        return ESP_ERR_INVALID_ARG;
    }
    return btc_host_cover(p, (uint32_t)len, width, height);
}
#endif

#if SOFTBR_WITH_BROWSING
/* The functions after it read it, lib_keep changes it: see btc_host_library */
static softbr_a2dp_library_t s_library;

static uint32_t lib_count(void *ctx, uint64_t folder)
{
    const softbr_a2dp_library_t *l = ctx;
    return l->count(l->ctx, folder);
}

static bool lib_item(void *ctx, uint64_t folder, uint32_t index, btc_item_t *out)
{
    const softbr_a2dp_library_t *l = ctx;
    softbr_a2dp_item_t it = { 0 };
    if (!l->item(l->ctx, folder, index, &it)) {
        return false;
    }
    *out = (btc_item_t){ .uid = it.uid, .folder = it.folder, .playable = it.playable, .name = it.name,
                         .artist = it.artist, .album = it.album, .duration_ms = it.duration_ms,
                         .picture = it.picture };
    return true;
}

static bool lib_play(void *ctx, uint64_t uid)
{
    const softbr_a2dp_library_t *l = ctx;
    return l->play && l->play(l->ctx, uid);
}

static uint32_t lib_search(void *ctx, uint64_t folder, const char *text)
{
    const softbr_a2dp_library_t *l = ctx;
    return l->search(l->ctx, folder, text);
}

static bool lib_add(void *ctx, uint64_t uid)
{
    const softbr_a2dp_library_t *l = ctx;
    return l->add(l->ctx, uid);
}

#if SOFTBR_WITH_COVER_ART
static uint32_t lib_picture(void *ctx, uint32_t number, uint32_t at, uint8_t *to, uint32_t room, btc_picture_t *info)
{
    const softbr_a2dp_library_t *l = ctx;
    softbr_a2dp_picture_t pic = { 0 };
    const size_t n = l->picture(l->ctx, number, at, to, room, &pic);
    *info = (btc_picture_t){ .len = (uint32_t)pic.len, .width = pic.width, .height = pic.height };
    return (uint32_t)n;
}
#endif

static void lib_keep(const void *library)
{
    s_library = *(const softbr_a2dp_library_t *)library;
}

esp_err_t softbr_a2dp_set_library(const softbr_a2dp_library_t *library)
{
    if (library && (!library->count || !library->item)) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!library) {
        return btc_host_library(NULL, NULL, NULL);
    }
    const btc_library_t l = { .ctx = &s_library, .name = library->name, .count = lib_count, .item = lib_item,
                              .play = lib_play, .search = library->search ? lib_search : NULL,
                              .add = library->add ? lib_add : NULL,
#if SOFTBR_WITH_COVER_ART
                              .picture = library->picture ? lib_picture : NULL,
#endif
    };
    return btc_host_library(&l, lib_keep, library);
}

esp_err_t softbr_a2dp_library_changed(void)
{
    return btc_host_library_changed();
}

esp_err_t softbr_a2dp_playing_list_changed(void)
{
    return btc_host_list_changed();
}
#endif

esp_err_t softbr_a2dp_set_play_status(softbr_a2dp_play_status_t status, uint32_t position_ms)
{
    return player(btc_player_status((unsigned)status, position_ms)); /* the same numbering */
}

esp_err_t softbr_a2dp_set_player_mode(softbr_a2dp_mode_t mode, uint8_t value, uint8_t allowed)
{
    return player(btc_player_mode((unsigned)mode, value, allowed));
}

esp_err_t softbr_a2dp_set_battery(softbr_a2dp_battery_t level)
{
    return player(btc_player_battery((unsigned)level));
}
#endif

uint8_t softbr_a2dp_get_volume(void)
{
    return s_up ? vol_from_host(bt_classic_get_volume()) : 0u;
}

void softbr_a2dp_get_status(softbr_a2dp_status_t *out)
{
    if (!out) {
        return;
    }
    memset(out, 0, sizeof(*out));
    if (!s_up) {
        return;
    }
    bt_classic_status_t st;
    bt_classic_get_status(&st);
    bt_classic_diag_t dg;
    bt_classic_get_diag(&dg);
    out->state = map_state(st.state);
    out->bonded = st.bonded;
    out->encrypted = st.encrypted;
    out->secure = st.secure;
    out->avrcp = st.avrcp_connected;
    out->sample_rate = st.sample_rate;
    out->bitpool = st.sbc_bitpool;
    memcpy(out->peer_addr, st.peer_addr, sizeof(out->peer_addr));
    memcpy(out->peer_name, st.peer_name, sizeof(out->peer_name));
    out->peer_name[sizeof(out->peer_name) - 1] = '\0';
    out->packets_sent = st.tx_frames;
    out->packets_dropped = st.tx_drops;
    out->pcm_underruns = dg.pcm_underruns;
    out->last_disconnect_reason = st.last_disconnect_reason;
}

#endif /* SOFTBR_WITH_SOURCE */

#if SOFTBR_WITH_PAIRING_CONFIRM
_Static_assert((int)SOFTBR_A2DP_PAIRING_BUTTON == BTC_CONFIRM_ASK && (int)SOFTBR_A2DP_PAIRING_DISPLAY == BTC_CONFIRM_DISPLAY &&
                   (int)SOFTBR_A2DP_PAIRING_KEYBOARD == BTC_CONFIRM_KEYBOARD && (int)SOFTBR_A2DP_PAIRING_TYPE == BTC_PAIR_TYPE &&
                   (int)SOFTBR_A2DP_PAIRING_COMPARE == BTC_PAIR_COMPARE && (int)SOFTBR_A2DP_PAIRING_ASK == BTC_PAIR_ASK &&
                   (int)SOFTBR_A2DP_PAIRING_SHOW == BTC_PAIR_SHOW && (int)SOFTBR_A2DP_PAIRING_DONE == BTC_PAIR_DONE,
               "softbr_a2dp.h and btc_lmp.h");

static portMUX_TYPE s_pairing_mux = portMUX_INITIALIZER_UNLOCKED;
static struct {
    softbr_a2dp_pairing_cb_t cb;
    void *ctx;
} s_pairing;

static void pairing_event(void *ctx, const bt_classic_pairing_t *q)
{
    softbr_a2dp_pairing_t p = { .event = (softbr_a2dp_pairing_event_t)q->what, .id = q->id, .number = q->number, .ok = q->ok };
    memcpy(p.addr, q->addr, sizeof(p.addr));
    (void)ctx;
    portENTER_CRITICAL(&s_pairing_mux);
    const softbr_a2dp_pairing_cb_t cb = s_pairing.cb;
    void *const cb_ctx = s_pairing.ctx;
    portEXIT_CRITICAL(&s_pairing_mux);
    if (cb) {
        cb(&p, cb_ctx);
    }
}

esp_err_t softbr_a2dp_set_pairing(softbr_a2dp_pairing_mode_t mode, softbr_a2dp_pairing_cb_t cb, void *ctx)
{
    if ((unsigned)mode > SOFTBR_A2DP_PAIRING_KEYBOARD || (mode != SOFTBR_A2DP_PAIRING_AUTO && !cb)) {
        return ESP_ERR_INVALID_ARG;
    }
    portENTER_CRITICAL(&s_pairing_mux);
    s_pairing.cb  = cb;
    s_pairing.ctx = ctx;
    portEXIT_CRITICAL(&s_pairing_mux);
    bt_classic_set_pairing((uint8_t)mode, cb ? pairing_event : NULL, NULL);
    return ESP_OK;
}

esp_err_t softbr_a2dp_answer_pairing(uint32_t id, bool yes)
{
    return bt_classic_answer_pairing(id, yes);
}

esp_err_t softbr_a2dp_pairing_key(uint32_t id, char key)
{
    return bt_classic_pairing_key(id, key);
}
#endif

#if BTC_LMP_LEVELS
_Static_assert((int)SOFTBR_A2DP_SECURITY_ENCRYPTED == BTC_LEVEL_ANY && (int)SOFTBR_A2DP_SECURITY_CHECKED == BTC_LEVEL_CHECKED &&
                   (int)SOFTBR_A2DP_SECURITY_SECURE == BTC_LEVEL_SECURE,
               "softbr_a2dp.h and btc_lmp.h");

esp_err_t softbr_a2dp_set_security(softbr_a2dp_security_t level)
{
    return (unsigned)level > SOFTBR_A2DP_SECURITY_SECURE ? ESP_ERR_INVALID_ARG : bt_classic_set_level((uint8_t)level);
}
#endif

#if SOFTBR_WITH_OOB
_Static_assert(SOFTBR_A2DP_OOB_BLOCK >= BTC_OOB_BLOCK_MAX, "the longest block fits");

esp_err_t softbr_a2dp_oob_create(uint8_t *block, size_t size, size_t *len)
{
    if (!block || !len) {
        return ESP_ERR_INVALID_ARG;
    }
    *len = 0;
    return softbr_host_up() ? bt_classic_oob_create(block, size, len) : ESP_ERR_INVALID_STATE;
}

esp_err_t softbr_a2dp_oob_accept(const uint8_t *block, size_t len, uint8_t addr[6])
{
    return softbr_host_up() ? bt_classic_oob_accept(block, len, addr) : ESP_ERR_INVALID_STATE;
}
#endif

#if SOFTBR_WITH_SNIFF
esp_err_t softbr_a2dp_set_sniff(uint32_t after_ms, uint16_t interval_ms)
{
    return bt_classic_set_sniff(after_ms, interval_ms);
}

uint16_t softbr_a2dp_sniff_interval(void)
{
    return bt_classic_sniff_ms();
}
#endif

int softbr_a2dp_bonds(softbr_a2dp_bond_t *out, int max_out)
{
    if (!softbr_host_up() || !out || max_out <= 0) {
        return 0;
    }
    bt_classic_saved_t saved[4];
    const int n = bt_classic_saved(saved, max_out < 4 ? max_out : 4);
    for (int i = 0; i < n; i++) {
        memcpy(out[i].addr, saved[i].addr, sizeof(out[i].addr));
        memcpy(out[i].name, saved[i].name, sizeof(out[i].name));
        out[i].name[sizeof(out[i].name) - 1] = '\0';
        out[i].checked = saved[i].checked;
        out[i].secure  = saved[i].secure;
    }
    return n;
}

esp_err_t softbr_a2dp_forget(const uint8_t addr[6])
{
    if (!softbr_host_up()) {
        return ESP_ERR_INVALID_STATE;
    }
    const esp_err_t err = bt_classic_forget(addr);
    if (SOFTBR_WITH_BONDS != 0) {
        sbr_store_sync(2000);
    }
    return err;
}

esp_err_t softbr_a2dp_forget_all(void)
{
    if (!softbr_host_up()) {
        return ESP_ERR_INVALID_STATE;
    }
    const esp_err_t err = bt_classic_forget_bonds();
    if (SOFTBR_WITH_BONDS != 0) {
        sbr_store_sync(2000);
    }
    return err;
}

#if SOFTBR_WITH_DIAG
/* What the library's tasks have never used of their stacks: to set their sizes by (docs/options.md, "Memory") */
static size_t memory_text(char *out, size_t size)
{
    static const char *const names[] = { "btc_evt", "btc_sbc", "softbr_rw", "br_host", "softbr_a2dp", "sbr_store",
                                         "softbr_sink", "softbr_snk_ev", "softbr_voice" };
    int n = snprintf(out, size, "heap: free %lu, least %lu; stack never used:",
                     (unsigned long)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
                     (unsigned long)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]) && n > 0 && (size_t)n < size; i++) {
        const TaskHandle_t t = xTaskGetHandle(names[i]);
        if (t) {
            n += snprintf(out + n, size - (size_t)n, " %s %lu", names[i],
                          (unsigned long)(uxTaskGetStackHighWaterMark(t) * sizeof(StackType_t)));
        }
    }
    if (n > 0 && (size_t)n < size) {
        n += snprintf(out + n, size - (size_t)n, "\n");
    }
    return n < 0 ? 0u : ((size_t)n < size ? (size_t)n : size - 1u);
}

size_t softbr_a2dp_diag_text(char *out, size_t size)
{
    if (!out || size == 0) {
        return 0;
    }
    out[0] = '\0';
    softbr_port_stats_t ps;
    softbr_port_get_stats(&ps);
    int n = snprintf(out, size, "port %s: h2c %lu (fail %lu) c2h %lu radio tx %lu rx %lu skip %lu err %lu (bits 0x%08lx) reabort %lu stuck %lu heard %lu sync %lu long %lu/%lu direct %lu\n",
                     softbr_port_name(), (unsigned long)ps.h2c, (unsigned long)ps.h2c_fail, (unsigned long)ps.c2h,
                     (unsigned long)ps.radio_tx, (unsigned long)ps.radio_rx, (unsigned long)ps.radio_skip,
                     (unsigned long)ps.radio_err, (unsigned long)ps.radio_err_bits,
                     (unsigned long)ps.radio_reabort, (unsigned long)ps.radio_unstuck, (unsigned long)ps.radio_rx_desc,
                     (unsigned long)ps.radio_rx_sync, (unsigned long)ps.radio_rx_long_sync,
                     (unsigned long)ps.radio_rx_long, (unsigned long)ps.radio_direct);
    if (n < 0 || (size_t)n >= size) {
        return n < 0 ? 0 : size - 1;
    }
    size_t len = (size_t)n;
    len += memory_text(out + len, size - len);
    if (!softbr_host_up() || len + 1 >= size) {
        return len;
    }
    bt_classic_diag_t d;
    bt_classic_get_diag(&d);
    n = snprintf(out + len, size - len,
                 "link: slots tx %lu rx %lu skipped %lu | sync %lu hec %lu/%lu crc %lu/%lu | ack %lu nak %lu "
                 "retx %lu\nmedia sent %lu lost %lu, confirmed by the peer %lu (with signaling), bitpool %u, busy %u%%, "
                 "underruns %lu, silence %lu ms, dropped %lu\nchannels %s (hop map %u, changed %u times)\n",
                 (unsigned long)d.slots_tx, (unsigned long)d.slots_rx, (unsigned long)d.slots_skipped,
                 (unsigned long)d.rx_sync_ok, (unsigned long)d.rx_hec_ok, (unsigned long)d.rx_hec_err,
                 (unsigned long)d.rx_crc_ok, (unsigned long)d.rx_crc_err, (unsigned long)d.tx_acks,
                 (unsigned long)d.tx_naks, (unsigned long)d.tx_retrans, (unsigned long)d.media_sent,
                 (unsigned long)d.media_lost, (unsigned long)d.acl_sdu_tx, (unsigned)d.bitpool,
                 (unsigned)d.link_busy_pct,
                 (unsigned long)d.pcm_underruns, (unsigned long)d.pcm_silence_ms, (unsigned long)d.pcm_dropped_frames,
                 d.chan_row,
                 (unsigned)d.hop_channels, (unsigned)d.hop_changes);
    if (n > 0) {
        len += (size_t)n < size - len ? (size_t)n : size - len - 1;
    }
    if (len + 1 < size) {
        n = snprintf(out + len, size - len,
                     "build: longest %u us, allowance %u us (keystream ready %u us), late %u, keystream ahead %u/%u, "
                     "fast picks %u\nsent after the answer: 1 slot %u, 3 %u, 5 %u, 7 %u, 9+ %u\n",
                     (unsigned)d.build_longest_us, (unsigned)d.build_allowance_us, (unsigned)d.fast_allowance_us,
                     (unsigned)d.pairs_late, (unsigned)d.ks_hits, (unsigned)(d.ks_hits + d.ks_misses),
                     (unsigned)d.fast_picks, (unsigned)d.gap_slots[0], (unsigned)d.gap_slots[1],
                     (unsigned)d.gap_slots[2], (unsigned)d.gap_slots[3], (unsigned)d.gap_slots[4]);
        if (n > 0) {
            len += (size_t)n < size - len ? (size_t)n : size - len - 1;
        }
    }
#if SOFTBR_WITH_AAC
    softbr_a2dp_aac_info_t ai;
    if (len + 1 < size && softbr_a2dp_aac_info(&ai) == ESP_OK && ai.asked) {
        n = snprintf(out + len, size - len, "aac: sink %s, stream %s, sent %lu lost %lu split %lu largest %u waiting %u\n",
                     ai.sink_aac ? "yes" : "no", ai.active ? "aac" : "sbc", (unsigned long)ai.units_sent,
                     (unsigned long)ai.units_lost, (unsigned long)ai.units_split, (unsigned)ai.largest_unit,
                     (unsigned)ai.fill_units);
        if (n > 0) {
            len += (size_t)n < size - len ? (size_t)n : size - len - 1;
        }
    }
#endif
    if (len + 8 < size) {
        len += (size_t)snprintf(out + len, size - len, "lmp: ");
        len += bt_classic_lmp_trace_text(out + len, size - len);
    }
    if (len + 10 < size) {
        len += (size_t)snprintf(out + len, size - len, "\nl2cap: ");
        len += bt_classic_l2cap_trace_text(out + len, size - len);
    }
    return len < size ? len : size - 1;
}
#endif
