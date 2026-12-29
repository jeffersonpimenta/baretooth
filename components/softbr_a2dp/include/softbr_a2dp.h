/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* Additional permission under AGPL section 7: see ADDITIONAL-PERMISSION.md */
/*
 * softbr_a2dp: Bluetooth Classic A2DP audio source (SBC) for chips whose radio is BLE-only: ESP32-C6, ESP32-C3,
 * ESP32-S3. Classic's basic-rate link layer runs in software ("Soft-BR") on the chip's BLE radio; the host stack
 * above it (LMP, L2CAP, SDP, AVDTP, AVRCP, SBC encoder) runs on the same chip.
 *
 * Typical use:
 *
 *   softbr_a2dp_config_t cfg = SOFTBR_A2DP_CONFIG_DEFAULT();
 *   cfg.device_name = "my speaker box";
 *   ESP_ERROR_CHECK(softbr_a2dp_init(&cfg));
 *   if (softbr_a2dp_connect_last() != ESP_OK) {
 *       softbr_a2dp_device_t found[8];
 *       int n = softbr_a2dp_scan(found, 8, 6000, true);
 *       for (int i = 0; i < n; i++) if (found[i].is_audio_sink && softbr_a2dp_connect(&found[i]) == ESP_OK) break;
 *   }
 *   softbr_a2dp_start();
 *   for (;;) softbr_a2dp_write(pcm, frames, 44100, 2, 100);
 *
 * One link at a time. All calls are thread-safe; scan/connect block (up to about 30 s for a connect).
 *
 * The other direction, a phone or a board that streams to this one, is softbr_a2dp_sink.h. The library is a source
 * (softbr_a2dp_init) or a sink (softbr_a2dp_sink_init) for a boot; the bonds and softbr_a2dp_diag_text below work in
 * both roles. Calls on the same link, as a phone has them: softbr_voice_init after softbr_a2dp_init (softbr_voice.h).
 *
 * "Needs SOFTBR_..." at a function names the menuconfig option it is built with (docs/options.md); without that
 * option an application that calls it does not link. All but the bonds, pairing, Sniff mode and
 * softbr_a2dp_diag_text need SOFTBR_A2DP_SOURCE.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char *device_name;   /* our Classic name, NULL: "BareTooth" */
    const char *legacy_pin;    /* PIN for pre-2.1 devices without Secure Simple Pairing, NULL: "0000" */
    uint8_t sbc_bitpool;       /* starting SBC bitpool 10..53, 0: 35 (about 229 kbit/s at 44.1 kHz joint stereo) */
    bool prefer_44k1;          /* take 44.1 kHz when the device offers 44.1 and 48 kHz */
    bool store_bonds;          /* keep pairing keys in NVS (namespace "softbr_a2dp"), so connect_last works after
                                * a restart; false: RAM only */
} softbr_a2dp_config_t;

#define SOFTBR_A2DP_CONFIG_DEFAULT() { \
    .device_name = "BareTooth",        \
    .legacy_pin = "0000",              \
    .sbc_bitpool = 35,                 \
    .prefer_44k1 = true,               \
    .store_bonds = true,               \
}

typedef struct {
    uint8_t addr[6];           /* BD_ADDR, little-endian (addr[5] is the most significant byte) */
    uint32_t class_of_device;  /* 24-bit Class of Device */
    uint16_t clock_offset;     /* from the inquiry, speeds up the connect */
    uint8_t page_scan_rep;     /* page scan repetition mode R0/R1/R2 = 0/1/2 */
    int8_t rssi;               /* dBm */
    bool is_audio_sink;        /* Class of Device says audio/rendering, or it lists the A2DP sink as a service */
    uint8_t services;          /* SOFTBR_A2DP_SERVICE_*: what it says it can do. 0: it said nothing (devices from
                                * before Bluetooth 2.1, a weak signal, SOFTBR_EIR off) */
    char name[64];             /* remote name (UTF-8), or a fallback made of class and address */
} softbr_a2dp_device_t;

#define SOFTBR_A2DP_SERVICE_SINK    0x01u /* plays music (headphones, speakers) */
#define SOFTBR_A2DP_SERVICE_SOURCE  0x02u /* sends music (phones, computers) */
#define SOFTBR_A2DP_SERVICE_HEADSET 0x04u /* takes calls (hands-free units, headsets) */
#define SOFTBR_A2DP_SERVICE_GATEWAY 0x08u /* has the calls (phones) */

typedef enum {
    SOFTBR_A2DP_IDLE = 0,
    SOFTBR_A2DP_SCANNING,
    SOFTBR_A2DP_CONNECTING,
    SOFTBR_A2DP_PAIRING,
    SOFTBR_A2DP_CONFIGURING,
    SOFTBR_A2DP_CONNECTED,     /* audio channel open, not streaming */
    SOFTBR_A2DP_STREAMING,
} softbr_a2dp_state_t;

typedef struct {
    softbr_a2dp_state_t state;
    bool bonded;
    bool encrypted;
    bool secure;               /* encrypted with AES-CCM (SOFTBR_SECURE_CONNECTIONS, and the device has it too) */
    bool avrcp;                /* remote control channel up (volume, play/pause keys) */
    uint32_t sample_rate;      /* negotiated: 44100, 48000, or 32000 (softbr_a2dp_set_sample_rate); 0 before */
    uint8_t bitpool;           /* current SBC bitpool (it adapts to the link) */
    uint8_t peer_addr[6];
    char peer_name[64];
    uint32_t packets_sent;     /* media packets sent since the link came up */
    uint32_t packets_dropped;  /* media packets dropped (link too slow) */
    uint32_t pcm_underruns;    /* times the PCM buffer ran dry while it was being written; not when the writer stayed
                                * away for more than 60 ms (softbr_a2dp_diag_text: "silence") */
    uint8_t last_disconnect_reason; /* HCI reason code of the last link loss */
} softbr_a2dp_status_t;

typedef enum {
    SOFTBR_A2DP_EVT_STATE = 0,   /* state changed: arg = (softbr_a2dp_state_t) new state */
    SOFTBR_A2DP_EVT_MEDIA_KEY,   /* the device sent a remote-control key: arg = softbr_a2dp_key_t; for FAST_FORWARD
                                  * and REWIND also when it is let go, then with SOFTBR_A2DP_KEY_RELEASED added */
    SOFTBR_A2DP_EVT_VOLUME,      /* the device changed the volume: arg = 0..127 */
    SOFTBR_A2DP_EVT_PLAYER_MODE, /* the device wants another mode (softbr_a2dp_set_player_mode): arg = mode << 8 |
                                  * value. Nothing has changed until the application calls that function again. */
    SOFTBR_A2DP_EVT_BATTERY,     /* the device told its battery: arg = softbr_a2dp_battery_t */
} softbr_a2dp_event_t;

typedef enum {
    SOFTBR_A2DP_KEY_PLAY = 1,
    SOFTBR_A2DP_KEY_PAUSE,
    SOFTBR_A2DP_KEY_STOP,
    SOFTBR_A2DP_KEY_NEXT,
    SOFTBR_A2DP_KEY_PREV,
    SOFTBR_A2DP_KEY_VOL_UP,
    SOFTBR_A2DP_KEY_VOL_DOWN,
    SOFTBR_A2DP_KEY_FAST_FORWARD, /* held: until it comes again with SOFTBR_A2DP_KEY_RELEASED */
    SOFTBR_A2DP_KEY_REWIND,
    SOFTBR_A2DP_KEY_MUTE,
    SOFTBR_A2DP_KEY_RELEASED = 0x80,
} softbr_a2dp_key_t;

/* A player's modes and their values, as in AVRCP. */
typedef enum {
    SOFTBR_A2DP_MODE_EQUALIZER = 1, /* 1 off, 2 on */
    SOFTBR_A2DP_MODE_REPEAT,        /* 1 off, 2 this track, 3 all tracks, 4 the group */
    SOFTBR_A2DP_MODE_SHUFFLE,       /* 1 off, 2 all tracks, 3 the group */
    SOFTBR_A2DP_MODE_SCAN,          /* play a few seconds of each: 1 off, 2 all tracks, 3 the group */
} softbr_a2dp_mode_t;

typedef enum {
    SOFTBR_A2DP_BATTERY_NORMAL = 0,
    SOFTBR_A2DP_BATTERY_LOW,
    SOFTBR_A2DP_BATTERY_CRITICAL,
    SOFTBR_A2DP_BATTERY_EXTERNAL, /* on external power */
    SOFTBR_A2DP_BATTERY_FULL,
} softbr_a2dp_battery_t;

/* Called from the library's own task (never from an interrupt); keep it short. */
typedef void (*softbr_a2dp_event_cb_t)(softbr_a2dp_event_t event, uint32_t arg, void *ctx);

/* Starts the radio path, Soft-BR and the host. Call once (or retry after a failure).
 * NVS: initializes NVS when store_bonds is true or CONFIG_ESP_PHY_CALIBRATION_AND_DATA_STORAGE is enabled, and never
 * erases it. If NVS has no free pages or a newer format, logs a warning and continues with bonds in RAM only.
 * Failure / retry: cleans up resources where the underlying calls allow (the C3/S3 rwbt port tears down on failure).
 * Underlying layers without a teardown API (NVS, an already-started radio port, the bond store, and the Classic host
 * once started) remain initialized; calling softbr_a2dp_init() again resumes from the failed step.
 * ESP_ERR_NOT_SUPPORTED: this chip's Soft-BR radio port does not work yet (see softbr_a2dp_backend).
 * ESP_ERR_INVALID_STATE: it runs already, or softbr_a2dp_sink_init or softbr_voice_init was called this boot. */
esp_err_t softbr_a2dp_init(const softbr_a2dp_config_t *cfg);

/* Which radio port runs, e.g. "esp32c6 libble_app hook" or "esp32c3 rwbt arbiter". */
const char *softbr_a2dp_backend(void);

void softbr_a2dp_set_event_cb(softbr_a2dp_event_cb_t cb, void *ctx);

/* Inquiry for duration_ms (5000..10000 is typical). Most devices say their name while they are found. resolve_names:
 * also ask the audio devices that did not (adds about a second for each). Returns the number of devices written to out, or < 0 on error.
 * Needs SOFTBR_SCAN. */
int softbr_a2dp_scan(softbr_a2dp_device_t *out, int max_out, uint32_t duration_ms, bool resolve_names);

/* Connect and open the audio channel; blocks until it is open or failed (up to about 30 s, longer while somebody
 * thinks a pairing over: softbr_a2dp_set_pairing).
 * ESP_ERR_TIMEOUT: no answer. ESP_ERR_NOT_ALLOWED: the device refused the audio channel (it is busy with another
 * phone or computer). ESP_FAIL: pairing failed or the link was lost. ESP_ERR_INVALID_STATE: a device has connected to
 * us (when connectable) before or during the attempt; that link stays. */
esp_err_t softbr_a2dp_connect(const softbr_a2dp_device_t *dev);
esp_err_t softbr_a2dp_connect_addr(const uint8_t addr[6]);
/* The device used last (ESP_ERR_NOT_FOUND if none is remembered). */
esp_err_t softbr_a2dp_connect_last(void);
/* Scan for scan_ms and connect the audio device with the strongest signal. Needs SOFTBR_SCAN. */
esp_err_t softbr_a2dp_connect_nearest(uint32_t scan_ms);

esp_err_t softbr_a2dp_start(void);       /* start streaming (AVDTP START) */
esp_err_t softbr_a2dp_stop(void);        /* suspend streaming, keep the link */
esp_err_t softbr_a2dp_disconnect(void);
/* From another task: ends a connect or a search that runs right now, usually within a second. The connect returns
 * ESP_ERR_NOT_FINISHED, the search what it has found so far. ESP_ERR_INVALID_STATE: neither runs. */
esp_err_t softbr_a2dp_cancel(void);

/* 16-bit PCM, interleaved when channels == 2, at any input rate (resampled to the negotiated rate).
 * timeout_ms > 0: wait for room, so a loop that only writes is paced by the stream (file players). While no stream runs
 * about 50 ms are taken, then nothing (0, after the timeout): the sound goes on there when it starts;
 * timeout_ms <= 0: never wait (producers with a clock of their own). Returns frames taken. */
size_t softbr_a2dp_write(const int16_t *pcm, size_t frames, uint32_t sample_rate, int channels, int timeout_ms);

/* SBC frames as stored in a file (8 subbands; 44.1 kHz and 16 blocks match the stream this library sets up),
 * re-encoded at the bitpool the link carries and at the volume. Takes whole frames and returns the bytes taken:
 * write the rest again with what follows. Waits as softbr_a2dp_write does. Needs SOFTBR_SBC_INPUT. */
size_t softbr_a2dp_write_sbc(const uint8_t *sbc, size_t len, int timeout_ms);

/* The SBC frame header at `hdr` (its first 4 bytes are read): the frame's length in bytes, and its sample rate and
 * samples per channel when asked for; 0 if it is not a frame softbr_a2dp_write_sbc takes. Needs SOFTBR_SBC_INPUT. */
size_t softbr_a2dp_sbc_frame_info(const uint8_t hdr[4], uint32_t *sample_rate, uint32_t *samples);

/* An encoder for making SBC files on the device, apart from the stream (it works with the stack down):
 * `sample_rate` 44100 or 32000 (softbr_a2dp_write_sbc frames must be at the stream's rate), joint stereo, 16 blocks,
 * 8 subbands, loudness allocation, at `bitpool` 2..250 (53, as tools/to_sbc.sh stores, gives files
 * softbr_a2dp_write_sbc re-encodes at the link's bitpool). NULL for another rate or when out of memory. */
#define SOFTBR_A2DP_SBC_FRAME_SAMPLES 128u /* PCM sample frames in one SBC frame */
typedef struct softbr_a2dp_sbc_encoder softbr_a2dp_sbc_encoder_t;
softbr_a2dp_sbc_encoder_t *softbr_a2dp_sbc_encoder_new(uint32_t sample_rate, uint8_t bitpool);
void softbr_a2dp_sbc_encoder_free(softbr_a2dp_sbc_encoder_t *enc);
size_t softbr_a2dp_sbc_encoder_frame_bytes(const softbr_a2dp_sbc_encoder_t *enc); /* every frame has this length */
/* One frame from SOFTBR_A2DP_SBC_FRAME_SAMPLES sample frames of PCM at the encoder's rate (`channels` 1 or 2,
 * interleaved):
 * its bytes at `out`; 0 when `cap` is smaller than a frame. */
size_t softbr_a2dp_sbc_encode(softbr_a2dp_sbc_encoder_t *enc, const int16_t *pcm, int channels, uint8_t *out,
                              size_t cap);

/* The low-pass softbr_a2dp_write passes 44.1 or 48 kHz PCM through on its way down to a 32 kHz stream, for making
 * 32 kHz files the same way: flat to 13 kHz, -6 dB at 15 kHz, -40 dB from 17 kHz (at 44.1 kHz in). One state per
 * stereo stream; every input frame in order, in place, before resampling. */
#define SOFTBR_A2DP_LOWPASS_TAPS 31u
typedef struct {
    int16_t hist[SOFTBR_A2DP_LOWPASS_TAPS][2];
    uint8_t pos;
} softbr_a2dp_lowpass_t;
void softbr_a2dp_lowpass_reset(softbr_a2dp_lowpass_t *lp);
void softbr_a2dp_lowpass(softbr_a2dp_lowpass_t *lp, int16_t *l, int16_t *r);

/* ---- AAC files, with CONFIG_SOFTBR_AAC=y (PlatformIO: -DSOFTBR_WITH_AAC=1) ----
 * AAC-LC frames from a file go to headphones that take AAC as they are: nothing is decoded or encoded, so the CPU does
 * little and the sound is the file's. The stream is SBC after connecting; softbr_a2dp_use_aac sets it up for AAC,
 * softbr_a2dp_use_sbc for SBC again, both before softbr_a2dp_start. While it is AAC only softbr_a2dp_write_aac feeds
 * it, the level is set in the headphones (volume over AVRCP), and the bit rate is the file's: it cannot give way to a
 * bad link as SBC does. softbr_a2dp_aac_link_load tells what a file asks of the link. examples/a2dp_aac reads .m4a, .m4b
 * and .aac files. */

/* Blocks while the stream is set up again (about a second, at most 14). ESP_OK: it is AAC-LC at `sample_rate` and
 * `channels` (1 or 2; a stream that is so already stays, so tracks follow without a gap). `peak_bitrate` in bit/s, 0
 * when not known. ESP_ERR_NOT_SUPPORTED: the headphones take no such AAC, the stream is SBC. ESP_ERR_INVALID_STATE: no
 * stream is set up. ESP_FAIL, ESP_ERR_TIMEOUT: the headphones did not go along; a new SBC stream is tried, and
 * softbr_a2dp_get_status shows whether it came about. */
esp_err_t softbr_a2dp_use_aac(uint32_t sample_rate, uint8_t channels, uint32_t peak_bitrate);
esp_err_t softbr_a2dp_use_sbc(void);

/* One raw AAC-LC frame ("access unit": 1024 samples, at most 1536 bytes, no ADTS header), waiting up to `timeout_ms`
 * for room. False: no room in time, or the stream is not AAC. About 13 KB of them wait at the low memory setting and
 * 32 KB at the standard one: seconds of sound. */
bool softbr_a2dp_write_aac(const uint8_t *unit, size_t len, int timeout_ms);
/* What was written and not sent yet is dropped (another track; softbr_a2dp_stop keeps it for the resume), or waited
 * for (the end of the last track: false if it did not go out in time). */
void softbr_a2dp_aac_flush(void);
bool softbr_a2dp_aac_drain(int timeout_ms);

typedef struct {
    bool     sink_aac;     /* the headphones take AAC: `caps` is their codec element (A2DP 1.4.1, 4.5.2) */
    bool     asked;        /* they were asked: at the first softbr_a2dp_use_aac of a link */
    uint8_t  caps[6];
    bool     active;       /* the stream is AAC, with the configuration `cfg`, at `sample_rate` and `channels` */
    uint8_t  cfg[6];
    uint32_t sample_rate;
    uint8_t  channels;
    uint32_t units_sent, units_lost; /* since the stream was set up for AAC */
    uint32_t units_split;            /* sent in more than one media packet */
    uint16_t largest_unit;           /* bytes */
    uint16_t fill_units;             /* written, not sent yet */
} softbr_a2dp_aac_info_t;
esp_err_t softbr_a2dp_aac_info(softbr_a2dp_aac_info_t *out);

/* The 3-slot packets a second, in tenths, that AAC of `avg_bitrate` bit/s takes, headers included: about 730 for
 * 64 kbit/s, 990 for 96 and 1210 for 128 at 44.1 kHz. The ESP32-C3 was measured to carry about 1480. */
uint32_t softbr_a2dp_aac_link_load(uint32_t avg_bitrate, uint32_t sample_rate);

/* From the next connect on: 32000 asks for a 32 kHz stream when the device offers it (more SBC bitpool on the same
 * air time; sound up to 16 kHz); anything else the usual 44.1 kHz. softbr_a2dp_get_status() tells the rate it got.
 * Needs SOFTBR_32K. */
void softbr_a2dp_set_sample_rate(uint32_t hz);

/* 0..127, sent to the device over AVRCP when it allows; without SOFTBR_AVRCP it scales the sound here only */
esp_err_t softbr_a2dp_set_volume(uint8_t volume);

/* ---- The player, for a device that shows it: a car radio, a speaker with a display (AVRCP) ----
 * May be called at any time, before a connection too. Without any of these the device sees a player without a track,
 * playing while the stream runs. Needs SOFTBR_TRACK_INFO. */
#define SOFTBR_A2DP_POSITION_KEEP 0xFFFFFFFFu
typedef struct {
    const char *title, *artist, *album, *genre; /* UTF-8, or NULL; copied, cut at 127 bytes, the genre at 31 (16
                                                 * with SOFTBR_COVER_ART) */
    uint32_t    track, tracks;                  /* its number and how many there are; 0: unknown */
    uint32_t    duration_ms;                    /* 0: unknown */
    uint64_t    uid;                            /* its own in the library (softbr_a2dp_set_library); 0: none */
} softbr_a2dp_track_t;
/* Another track, from its start; NULL: none. The position then runs by itself while the player plays. */
esp_err_t softbr_a2dp_set_track(const softbr_a2dp_track_t *track);

/* The picture of that track, for a device that shows it (AVRCP cover art): a JPEG, which devices expect at 200 x 200
 * pixels and with 10 to 20 KB; width and height are its own. Not copied: the bytes have to stay as they are until a
 * later call has returned ESP_OK; len 0: none. First the picture, then softbr_a2dp_set_track: the device asks when it
 * hears of the track. The music goes first: a picture of 15 KB takes some seconds. After an error the picture is the
 * one it was, and still read: ESP_ERR_INVALID_ARG: not a JPEG, or a width or height of 0; ESP_ERR_TIMEOUT: a callback
 * of the application keeps the host's task. Needs SOFTBR_COVER_ART, which is off unless asked for. */
esp_err_t softbr_a2dp_set_cover(const void *jpeg, size_t len, uint16_t width, uint16_t height);

typedef enum {
    SOFTBR_A2DP_PLAY_STOPPED = 0,
    SOFTBR_A2DP_PLAY_PLAYING,
    SOFTBR_A2DP_PLAY_PAUSED,
    SOFTBR_A2DP_PLAY_SEEK_FORWARD,
    SOFTBR_A2DP_PLAY_SEEK_BACK,
    SOFTBR_A2DP_PLAY_AUTO = 0xFE, /* as the stream: playing or paused (from the start) */
} softbr_a2dp_play_status_t;
/* What the player does, and where in the track it is (SOFTBR_A2DP_POSITION_KEEP: no jump). */
esp_err_t softbr_a2dp_set_play_status(softbr_a2dp_play_status_t status, uint32_t position_ms);

/* The player has this mode, at `value`, and takes the values of `allowed` (bit n: value n); allowed 0: it does not.
 * The device can then ask for another value: SOFTBR_A2DP_EVT_PLAYER_MODE. ESP_ERR_INVALID_ARG: a value that the mode
 * does not have (softbr_a2dp_mode_t). */
esp_err_t softbr_a2dp_set_player_mode(softbr_a2dp_mode_t mode, uint8_t value, uint8_t allowed);

/* The battery of this board. */
esp_err_t softbr_a2dp_set_battery(softbr_a2dp_battery_t level);

/* ---- Folders and tracks, for a device that can browse them: a car radio (AVRCP browsing) ----
 * Needs SOFTBR_BROWSING, which is off unless asked for. */
#define SOFTBR_A2DP_FOLDER_ROOT        ((uint64_t)0u)
#define SOFTBR_A2DP_FOLDER_NOW_PLAYING (~(uint64_t)0u) /* not a folder: the list that is playing */
#define SOFTBR_A2DP_FOLDER_RESULTS     (~(uint64_t)1u) /* nor is this: what the last search has found */
/* A folder or a track. Texts are UTF-8, NULL or empty when there is none; 127 bytes of each are told. */
typedef struct {
    uint64_t    uid;         /* its own in the whole library, never 0 */
    bool        folder;
    bool        playable;    /* a folder that can be played as a whole; every track can */
    const char *name;
    const char *artist;
    const char *album;
    uint32_t    duration_ms; /* 0: unknown */
    uint32_t    picture;     /* a track's; 0: none. In a library a number of your own, 1 to 4,999,999, which `picture`
                              * below then gets; tracks of one album can share it. Another picture, another number:
                              * devices keep them. From a source: for softbr_a2dp_sink_browse_picture */
} softbr_a2dp_item_t;
typedef struct {
    size_t   len;           /* of the whole JPEG; 0: there is none (any more) */
    uint16_t width, height;
} softbr_a2dp_picture_t;
/* The library as the device sees it: it goes from folder to folder, at most 8 deep, and asks for the items in each.
 * The calls come from the host's task, which the link waits for: answer from memory within a few ms, and call no
 * function of this library that blocks. */
typedef struct {
    const char *name;                                                 /* the player's; stays valid */
    uint32_t  (*count)(void *ctx, uint64_t folder);                   /* items in a folder; 0 for a list there is not */
    bool      (*item)(void *ctx, uint64_t folder, uint32_t index, softbr_a2dp_item_t *out); /* texts: valid until the
                                                                       * next call */
    bool      (*play)(void *ctx, uint64_t uid);                       /* play this one: note it and return; false: no */
    void       *ctx;
    /* Both may be left out. */
    uint32_t  (*search)(void *ctx, uint64_t folder, const char *text); /* look in this folder and all below it: how many
                                                                       * match, which `item` then gives as those of
                                                                       * SOFTBR_A2DP_FOLDER_RESULTS until the next one */
    bool      (*add)(void *ctx, uint64_t uid);                        /* put it into the list that plays: note it, return,
                                                                       * then softbr_a2dp_playing_list_changed; false:
                                                                       * the list is full */
    /* The pictures of the tracks, if there are any: a JPEG of 200 x 200 pixels, asked for a piece at a time while the
     * music goes on. The bytes from `at` on go into `to`, as many as are there and `room` at most; return how many, and
     * say in `out` what the whole picture is, every time. A file on a card is slow: the first call has a few ms like the
     * others. Needs SOFTBR_COVER_ART. */
    size_t    (*picture)(void *ctx, uint32_t picture, size_t at, void *to, size_t room, softbr_a2dp_picture_t *out);
} softbr_a2dp_library_t;
/* NULL: none. Before a device connects: it asks for what there is at the start. The struct is copied. From a task of
 * your own: ESP_ERR_INVALID_STATE in a callback. ESP_ERR_TIMEOUT: a callback of the application keeps the host's task,
 * and the library is the one it was. */
esp_err_t softbr_a2dp_set_library(const softbr_a2dp_library_t *library);
/* After any change of the library: the device then forgets what it knew, also the numbers of items. */
esp_err_t softbr_a2dp_library_changed(void);
/* After a change of the list that plays alone: the device asks for that list again and stays in its folder. */
esp_err_t softbr_a2dp_playing_list_changed(void);
uint8_t softbr_a2dp_get_volume(void);

/* From any task, also one that holds locks of its own; not from an interrupt. */
void softbr_a2dp_get_status(softbr_a2dp_status_t *out);

/* Let others find us (discoverable: inquiry scan) and open a link to us (connectable: page scan); we are then the
 * peripheral of that link. Off after softbr_a2dp_init. As a source this is of use on the ESP32-C6: an ESP32-C3 or S3 as
 * the peripheral sends too little for audio to a central that takes 1-slot packets only (docs/peripheral-role.md).
 * A device we have no bond with can pair only while we are discoverable; set_scan(false, true) lets known devices back
 * in and nobody else. Needs SOFTBR_INCOMING. */
esp_err_t softbr_a2dp_set_scan(bool discoverable, bool connectable);

/* ---- Pairing with a person's yes, for sources, sinks and calls alike ----
 * Without this a new device pairs by itself whenever it is allowed to at all (softbr_a2dp_set_scan): fine for a speaker
 * that is made discoverable with a button, but it does not show who is at the other end. Needs SOFTBR_PAIRING_CONFIRM. */
typedef enum {
    SOFTBR_A2DP_PAIRING_AUTO = 0, /* no questions; the default */
    SOFTBR_A2DP_PAIRING_BUTTON,   /* the board has a button: a device that comes to us pairs after a yes */
    SOFTBR_A2DP_PAIRING_DISPLAY,  /* ... and a display: both devices show a number, which tells that nobody sits between */
    SOFTBR_A2DP_PAIRING_KEYBOARD, /* it has keys for digits and no display: the number that the other device shows is typed
                                   * here, which tells the same */
} softbr_a2dp_pairing_mode_t;
typedef enum {
    SOFTBR_A2DP_PAIRING_COMPARE = 0, /* does the other device show `number` too? Wants an answer */
    SOFTBR_A2DP_PAIRING_ASK,         /* may this device pair? One of the two has no display, so nothing shows who is at
                                      * the other end. Wants an answer */
    SOFTBR_A2DP_PAIRING_SHOW,        /* show `number`, to be typed on the other device; only a no is an answer */
    SOFTBR_A2DP_PAIRING_TYPE,        /* the other device shows a number, to be typed here: softbr_a2dp_pairing_key. If it
                                      * has keys only as well, the same number of your own on both. Or a no */
    SOFTBR_A2DP_PAIRING_DONE,        /* over, `ok`: paired. Comes once for every question: clear the display */
} softbr_a2dp_pairing_event_t;
typedef struct {
    softbr_a2dp_pairing_event_t event;
    uint32_t id;     /* of the question, for the answer; DONE has that of the question it ends */
    uint8_t  addr[6];
    uint32_t number; /* 0..999999: always show six digits ("%06u") */
    bool     ok;
} softbr_a2dp_pairing_t;
/* On the host's task: keep it short, and answer from it or later from any other. */
typedef void (*softbr_a2dp_pairing_cb_t)(const softbr_a2dp_pairing_t *pairing, void *ctx);
/* May be called before softbr_a2dp_init, or softbr_a2dp_sink_init or softbr_voice_init. Devices already paired are not
 * asked about again. A device that we connect to and that has no display (headphones) pairs without a question: it was
 * picked already. ESP_ERR_INVALID_ARG: a mode other than AUTO needs a callback. */
esp_err_t softbr_a2dp_set_pairing(softbr_a2dp_pairing_mode_t mode, softbr_a2dp_pairing_cb_t cb, void *ctx);
/* The answer to the question with this `id`, once; none within 25 s is a no. ESP_ERR_INVALID_STATE: that question is
 * over, so a yes that comes late never counts for the next one. */
esp_err_t softbr_a2dp_answer_pairing(uint32_t id, bool yes);
/* A key pressed for SOFTBR_A2DP_PAIRING_TYPE: '0' to '9' (six at most; a further one is ignored), '\b' takes the last one
 * back, '\r' or '\n' is Enter. The other device is told of each key, not which. Each gives 25 s for the next one; the limit
 * for them all is 40 s, or 70 s when this board made the connection. ESP_ERR_INVALID_ARG: another key. ESP_ERR_INVALID_STATE: that question is over.
 * ESP_ERR_NO_MEM: 16 keys are waiting (each takes 20 to 100 ms). */
esp_err_t softbr_a2dp_pairing_key(uint32_t id, char key);

/* ---- Pairing with data passed another way, for sources, sinks and calls alike ----
 * One device hands the other a block of data over NFC, a cable or another radio, and Bluetooth then checks that it talks to
 * the one the block came from: nobody can sit between, and no display is needed. One direction is enough. The block is
 * the standard one ("application/vnd.bluetooth.ep.oob" on an NFC tag, as phones read it). Needs SOFTBR_OOB.
 *
 * To give: softbr_a2dp_oob_create makes a new block about this board, good for one pairing. Whoever has it may pair, also
 * while the board is only connectable and whatever softbr_a2dp_set_pairing says, so give it to nobody else. It is good
 * until a pairing has used it, a newer one is made or the board restarts. The task that calls it computes for 30 ms, or
 * 200 with SOFTBR_SECURE_CONNECTIONS, and needs 3 KB of stack. ESP_ERR_INVALID_SIZE: `size`. ESP_ERR_INVALID_STATE: no
 * init yet, or a pairing uses the last block right now.
 *
 * To take: softbr_a2dp_oob_accept reads a block of another device and says whose it is: connect to `addr`
 * (softbr_a2dp_connect_addr), or let it connect. It then pairs only as the block says. When that fails the block is used
 * up, and the device is refused until there is a new one, or until NULL here takes the demand back: it then pairs without a
 * check, as before. A link that breaks off in the middle leaves the block good for the next try. After a restart nothing of
 * this is known. ESP_ERR_NOT_FOUND: an address alone, as on the tag of many headphones (`addr` has it): nothing to check,
 * it pairs as ever. ESP_ERR_NOT_SUPPORTED: the block is for Secure Connections only, which this build does not have.
 * ESP_ERR_INVALID_ARG: no such block. ESP_ERR_INVALID_STATE: no init yet, or a pairing with that device, or with an
 * earlier block, is under way right now: it would not go by this one. */
#define SOFTBR_A2DP_OOB_BLOCK 120 /* room for any block that softbr_a2dp_oob_create makes */
esp_err_t softbr_a2dp_oob_create(uint8_t *block, size_t size, size_t *len);
esp_err_t softbr_a2dp_oob_accept(const uint8_t *block, size_t len, uint8_t addr[6]);

/* ---- What a device has to prove, for sources, sinks and calls alike ----
 * Every link is encrypted. By default any pairing will do, also one that shows nobody who is at the other end. With
 * _CHECKED only one that does counts: a number compared on both devices or typed on one (softbr_a2dp_set_pairing with
 * _DISPLAY or _KEYBOARD), or data passed another way (softbr_a2dp_oob_create, _accept). A device that has neither a
 * display nor keys, like most headphones, cannot do the first two, one from before Bluetooth 2.1 none of them: they are
 * refused. _SECURE asks for Secure Connections on top (SOFTBR_SECURE_CONNECTIONS), which many devices lack.
 *
 * For links that begin from now on: call it before the init functions or while nothing is connected. A device that paired
 * with less before has to pair again, as a new one does. And whatever is set here: when the board connects to a device that
 * was checked once, and that says it has lost the key, only another check will do, until softbr_a2dp_forget. The level is not
 * stored. Needs SOFTBR_PAIRING_CONFIRM or SOFTBR_OOB.
 * ESP_ERR_NOT_SUPPORTED: _SECURE in a build without SOFTBR_SECURE_CONNECTIONS. ESP_ERR_INVALID_ARG: no such level. */
typedef enum {
    SOFTBR_A2DP_SECURITY_ENCRYPTED = 0, /* the default */
    SOFTBR_A2DP_SECURITY_CHECKED,       /* ... with a device that was checked when it paired */
    SOFTBR_A2DP_SECURITY_SECURE,        /* ... and with P-256 and AES-CCM ("Secure Connections Only") */
} softbr_a2dp_security_t;
esp_err_t softbr_a2dp_set_security(softbr_a2dp_security_t level);

/* ---- Sniff mode, for sources, sinks and calls alike ----
 * While nothing plays the two devices can agree to meet only every so often: both radios are off in between, and what is
 * sent waits for the next meeting. Music or a call ends it by itself. A request of the other device is taken unless
 * something plays. Ours: after after_ms without anything said (0, the default: we do not ask), every interval_ms
 * (8..1000; 500 is common; 0 with after_ms 0). A shorter supervision timeout shortens it, and the other device may
 * refuse. May be called before the init functions. ESP_ERR_INVALID_ARG: the interval. Needs SOFTBR_SNIFF. */
esp_err_t softbr_a2dp_set_sniff(uint32_t after_ms, uint16_t interval_ms);
/* The interval of the link now, in ms; 0: not in Sniff mode. */
uint16_t softbr_a2dp_sniff_interval(void);

/* Remembered (paired) devices, most recent first (up to four). Without SOFTBR_BONDS they last until the restart. */
typedef struct {
    uint8_t addr[6];
    char name[64];
    bool checked; /* the pairing showed who is at the other end (softbr_a2dp_set_security) */
    bool secure;  /* it was one with Secure Connections */
} softbr_a2dp_bond_t;
int softbr_a2dp_bonds(softbr_a2dp_bond_t *out, int max_out);
esp_err_t softbr_a2dp_forget(const uint8_t addr[6]);
esp_err_t softbr_a2dp_forget_all(void);

/* Link and stream counters plus the last link's LMP/L2CAP traces as text, for logs and bug reports.
 * Returns the characters written (without the final zero). Needs SOFTBR_DIAG. */
size_t softbr_a2dp_diag_text(char *out, size_t size);

#ifdef __cplusplus
}
#endif
