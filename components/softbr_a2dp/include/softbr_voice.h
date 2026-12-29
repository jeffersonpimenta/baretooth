/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* Additional permission under AGPL section 7: see ADDITIONAL-PERMISSION.md */
/*
 * softbr_voice: Bluetooth Classic voice on chips whose radio is BLE-only (ESP32-C6, ESP32-C3, ESP32-S3): the
 * Hands-Free Profile 1.8 and the Headset Profile 1.2, as the Audio Gateway (a phone's part) or as the Hands-Free unit
 * or Headset (a headset's part), with SCO (HV3) or eSCO (EV3) links and the CVSD and mSBC (wide band) codecs.
 * Typical use, a headset:
 *   softbr_voice_config_t cfg = SOFTBR_VOICE_CONFIG_DEFAULT();
 *   cfg.side = SOFTBR_VOICE_HF;
 *   softbr_voice_set_mic_cb(fill_from_microphone, NULL);   (8 or 16 kHz mono, called for every packet)
 *   softbr_voice_set_speaker_cb(play, NULL);
 *   ESP_ERROR_CHECK(softbr_voice_init(&cfg));
 *   softbr_voice_set_scan(true, true);        (or softbr_voice_connect_addr / softbr_voice_connect_last)
 * then softbr_voice_answer, softbr_voice_hangup, softbr_voice_audio and the events. One link at a time. docs/voice.md.
 *
 * Music and calls on the one link: softbr_a2dp_sink_init first and then softbr_voice_init is a headset or a car kit
 * (side SOFTBR_VOICE_HF), softbr_a2dp_init and then softbr_voice_init a phone's part (SOFTBR_VOICE_AG). The other
 * order does not work. All three before a link and before set_scan, which shows other devices both.
 *   - A call goes first. A source's stream is suspended when the audio of a call is asked for and starts again by
 *     itself a second after it has gone; softbr_a2dp_write takes nothing meanwhile (it waits out its timeout), and the
 *     state is SOFTBR_A2DP_CONNECTED. softbr_a2dp_start during a call: the stream starts after it.
 *   - A sink plays no music while the audio of a call is up. With SOFTBR_VOICE_OUT_I2S and no pins of its own (-1), or
 *     the sink's, the call comes out of the sink's I2S output, on both channels, with its amplifier enable.
 *   - softbr_a2dp_connect_addr and the like, softbr_a2dp_sink_connect_addr and softbr_voice_connect_addr are the same
 *     then: they set up the music, and return when that is there; the calls follow within some seconds
 *     (SOFTBR_VOICE_EVT_CONNECTED). With a device that has calls only they return once the calls are there, at the
 *     earliest 6 s after the link was set up, and the state stays SOFTBR_A2DP_CONFIGURING (of a sink:
 *     SOFTBR_A2DP_SINK_CONFIGURING).
 *   - device_name, legacy_pin and store_bonds are those of the first init.
 *
 * Needs the menuconfig option SOFTBR_VOICE; "Needs SOFTBR_..." at a function names a further one (docs/options.md).
 * Without it an application that calls the function does not link.
 *
 * Voice on the ESP32-C3 and S3 needs them to be the central: they page (connect). When a phone or gateway connects to
 * them instead, the link comes up but no voice is sent (docs/peripheral-role.md). A C6 does both. As the central a C3
 * or S3 gives the ACL a voice instance now and then (a lost packet each, docs/hardware-hacks.md 88).
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SOFTBR_VOICE_AG = 0, /* Audio Gateway: serves HFP AG and HSP AG, asks for the audio connection */
    SOFTBR_VOICE_HF,     /* Hands-Free unit and Headset: serves HFP HF and HSP HS */
} softbr_voice_side_t;

/* Where the received audio goes (bits): the callback (softbr_voice_set_speaker_cb), the USB port (blocks that
 * tools/sink_capture.py records, as the A2DP sink's), I2S (mono, 16-bit, at the codec's rate). */
#define SOFTBR_VOICE_OUT_CB  0x01u
#define SOFTBR_VOICE_OUT_USB 0x02u
#define SOFTBR_VOICE_OUT_I2S 0x04u

typedef struct {
    const char *device_name;  /* our Classic name, NULL: "BareTooth voice" */
    const char *legacy_pin;   /* NULL: "0000" */
    bool store_bonds;         /* keep pairing keys in NVS */
    softbr_voice_side_t side;
    bool hsp_only;            /* HSP only (no HFP records, no HFP asked for) */
    bool wide_band;           /* offer mSBC (HFP codec negotiation); CVSD always */
    bool sco;                 /* the AG asks for SCO with HV3 for CVSD instead of eSCO with EV3 (mSBC needs eSCO) */
    uint8_t outputs;          /* SOFTBR_VOICE_OUT_* */
    struct {
        int bclk, ws, dout;   /* I2S pins (SOFTBR_VOICE_OUT_I2S); next to a sink with I2S -1: its output */
    } i2s;
    uint32_t class_of_device; /* shown when discoverable, 0: by side (0x200404 headset, 0x5A020C phone) */
    /* AG, both need SOFTBR_VOICE_CALL_OPTIONS. in_band_ring: the ring tone comes from us over the audio connection,
     * which then starts with the ringing: the microphone callback plays it until the call is answered. assistant: we
     * have voice recognition, and a headset may start it (SOFTBR_VOICE_EVT_ASSISTANT). assistant_status, with assistant:
     * the application also tells what it does (softbr_voice_assistant_state), which a headset may wait for before its
     * user speaks, and may give the texts (softbr_voice_assistant_text). */
    bool in_band_ring;
    bool assistant;
    bool assistant_status;
    /* These need SOFTBR_VOICE_CALL_OPTIONS too. echo_cancelling: our audio callbacks cancel echo and noise. HF: the phone
     * is asked to leave its own off; AG: a headset may ask us to (SOFTBR_VOICE_EVT_ECHO). network: AG: the name of the
     * mobile network for the headset's display, 16 characters at most; it must stay valid. NULL: "Soft-BR". */
    bool echo_cancelling;
    const char *network;
    /* AG, with SOFTBR_VOICE_CALL_OPTIONS: a headset with voice dialling of its own may ask us for the number that goes
     * with a new voice tag (SOFTBR_VOICE_EVT_VOICE_TAG, softbr_voice_tag_number) */
    bool voice_tags;
} softbr_voice_config_t;

#define SOFTBR_VOICE_CONFIG_DEFAULT() { \
    .device_name = "BareTooth voice",   \
    .legacy_pin = "0000",               \
    .store_bonds = true,                \
    .side = SOFTBR_VOICE_HF,            \
    .hsp_only = false,                  \
    .wide_band = true,                  \
    .sco = false,                       \
    .outputs = SOFTBR_VOICE_OUT_CB,     \
    .i2s = { -1, -1, -1 },              \
    .class_of_device = 0,               \
    .in_band_ring = false,              \
    .assistant = false,                 \
    .assistant_status = false,          \
    .echo_cancelling = false,           \
    .network = NULL,                    \
    .voice_tags = false,                \
}

/* Two calls at a time, as phones have them: the call of SOFTBR_VOICE_EVT_CALL and another one next to it. What to do
 * with them (softbr_voice_calls): */
typedef enum {
    SOFTBR_VOICE_CALLS_END_OTHER = 0, /* end the held call, or refuse the waiting one; joined: end the other one */
    SOFTBR_VOICE_CALLS_END_CURRENT,   /* end the current call and take the other one */
    SOFTBR_VOICE_CALLS_SWAP,          /* hold the current call and take the other one; with one call: hold it, or
                                       * take it back */
    SOFTBR_VOICE_CALLS_JOIN,          /* all of them together */
    SOFTBR_VOICE_CALLS_CONNECT,       /* the two with each other, without us */
    /* For joined calls. HF: these and END_OTHER only with a phone that has "enhanced call control". */
    SOFTBR_VOICE_CALLS_END_ONE,       /* end the current one, the other one goes on */
    SOFTBR_VOICE_CALLS_PRIVATE,       /* go on with the current one alone, hold the other one */
    SOFTBR_VOICE_CALLS_PRIVATE_OTHER, /* go on with the other one alone, hold the current one */
} softbr_voice_calls_t;

/* What voice recognition does, several at a time */
#define SOFTBR_VOICE_ASSISTANT_LISTENS 1u
#define SOFTBR_VOICE_ASSISTANT_SPEAKS  2u
#define SOFTBR_VOICE_ASSISTANT_THINKS  4u
/* A text of it */
typedef enum {
    SOFTBR_VOICE_TEXT_HEARD = 0, /* what the user said */
    SOFTBR_VOICE_TEXT_SAID,      /* what the assistant says */
    SOFTBR_VOICE_TEXT_QUESTION,  /* the same, and it waits for an answer */
    SOFTBR_VOICE_TEXT_PROBLEM,   /* the same, about something that went wrong */
} softbr_voice_text_t;
typedef enum {
    SOFTBR_VOICE_TEXT_NEW = 1,   /* another text, with another number */
    SOFTBR_VOICE_TEXT_REPLACE,   /* in place of what there is with this number and kind */
    SOFTBR_VOICE_TEXT_APPEND,    /* after it */
} softbr_voice_text_op_t;
#define SOFTBR_VOICE_TEXT_MAX 200u /* bytes of one, UTF-8; the rest of a longer one goes with SOFTBR_VOICE_TEXT_APPEND.
                                    * What a phone sends beyond that is cut off */
/* The parts of the value of SOFTBR_VOICE_EVT_ASSISTANT_TEXT */
#define SOFTBR_VOICE_TEXT_ID(value)   ((uint16_t)((unsigned)(value) >> 16))
#define SOFTBR_VOICE_TEXT_KIND(value) ((softbr_voice_text_t)(((unsigned)(value) >> 8) & 0xFFu))
#define SOFTBR_VOICE_TEXT_OP(value)   ((softbr_voice_text_op_t)((unsigned)(value) & 0xFFu))

/* The phone's indicators a headset may show, and their highest values (the lowest is 0) */
typedef enum {
    SOFTBR_VOICE_IND_SERVICE = 0, /* 1: a network */
    SOFTBR_VOICE_IND_SIGNAL,      /* 5 */
    SOFTBR_VOICE_IND_ROAMING,     /* 1 */
    SOFTBR_VOICE_IND_BATTERY,     /* 5: the phone's battery */
} softbr_voice_indicator_t;

typedef enum {
    SOFTBR_VOICE_EVT_LINK = 0,   /* value 1: the link is up (encrypted), 0: gone */
    SOFTBR_VOICE_EVT_CONNECTED,  /* value 1: the service level connection is up (HFP or HSP), 0: it ended */
    SOFTBR_VOICE_EVT_CODEC,      /* value: 1 CVSD, 2 mSBC, agreed for the next audio connection */
    SOFTBR_VOICE_EVT_AUDIO,      /* value: the codec of the audio connection that is up (1 CVSD, 2 mSBC), 0: down */
    SOFTBR_VOICE_EVT_CALL,       /* value: 0 none, 1 incoming, 2 dialing, 3 alerting, 4 active; with
                                  * SOFTBR_VOICE_CALL_OPTIONS also 5: on hold instead of answered (softbr_voice_hold_ringing) */
    SOFTBR_VOICE_EVT_RING,       /* HF: the AG rings; value 1: its ring tone comes over the audio connection */
    SOFTBR_VOICE_EVT_CLIP,       /* HF: the number of the current call (text): the caller's, with every ring; with
                                  * SOFTBR_VOICE_CALL_OPTIONS also of a call that is dialled or ran before we came */
    SOFTBR_VOICE_EVT_DIAL,       /* AG: the HF dials (text, empty: the last number again) */
    SOFTBR_VOICE_EVT_BUTTON,     /* AG: an HSP headset pressed its button */
    SOFTBR_VOICE_EVT_SPEAKER,    /* value 0..15: the speaker gain the peer set */
    SOFTBR_VOICE_EVT_MIC,        /* value 0..15: the microphone gain */
    /* With SOFTBR_VOICE_CALL_OPTIONS: */
    SOFTBR_VOICE_EVT_OTHER_CALL, /* the call next to the current one. value: 0 none, 1 waiting (it rings), 2 held,
                                  * 3 joined (HF: up to 5 s late when the phone did it); text: its number when known */
    SOFTBR_VOICE_EVT_CALLS,      /* AG: the headset asked for this (value: softbr_voice_calls_t). It is done as far as
                                  * the headset is concerned; events for the calls follow */
    SOFTBR_VOICE_EVT_TONE,       /* AG: the headset sends a tone (value: '0'..'9', '*', '#', 'A'..'D') */
    SOFTBR_VOICE_EVT_ASSISTANT,  /* voice recognition began (value 1) or ended (0), by either side. AG with
                                  * assistant_status: 2: it runs, and the user is there to listen and to speak: stop
                                  * what is being said; from headsets that have the feature, also once the audio is up */
    SOFTBR_VOICE_EVT_BATTERY,    /* AG: the headset's battery, value 0..100 */
    SOFTBR_VOICE_EVT_INDICATOR,  /* HF: value: softbr_voice_indicator_t << 8 | its level */
    SOFTBR_VOICE_EVT_ECHO,       /* AG with echo_cancelling: value 0: the headset does it, leave ours off for this
                                  * connection; 1: ours is wanted, as at the start of every connection */
    SOFTBR_VOICE_EVT_NETWORK,    /* HF: the name of the phone's mobile network (text) */
    SOFTBR_VOICE_EVT_ASSISTANT_STATE, /* HF: value: what the phone's assistant does now, SOFTBR_VOICE_ASSISTANT_*. Only
                                  * from phones that tell it */
    SOFTBR_VOICE_EVT_ASSISTANT_TEXT,  /* HF: text: what it heard or says; value: SOFTBR_VOICE_TEXT_ID, _KIND, _OP */
    SOFTBR_VOICE_EVT_SAFETY,     /* AG: the headset's safety mode is on (value 1) or off (0) */
    SOFTBR_VOICE_EVT_VOICE_TAG,  /* AG with voice_tags: the headset wants a number for a voice tag: softbr_voice_tag_number
                                  * within 10 s. HF: the phone's answer (text; empty: none) */
} softbr_voice_event_t;

/* From the library's tasks; keep them short. text may be NULL. Connect, disconnect, set_scan and the start of the music
 * (softbr_a2dp_start, softbr_a2dp_sink_start) return ESP_ERR_INVALID_STATE in an event callback: call them from a task
 * of your own. */
typedef void (*softbr_voice_event_cb_t)(softbr_voice_event_t ev, int value, const char *text, void *ctx);
/* The microphone: fill n samples at rate (8000 for CVSD, 16000 for mSBC), called once per voice packet. Not set:
 * silence. */
typedef void (*softbr_voice_mic_cb_t)(int16_t *pcm, size_t n, uint32_t rate, void *ctx);
/* The speaker: n samples at rate, with the losses concealed. */
typedef void (*softbr_voice_speaker_cb_t)(const int16_t *pcm, size_t n, uint32_t rate, void *ctx);

typedef struct {
    bool link, slc, audio;
    bool secure;              /* the link is encrypted with AES-CCM (Secure Connections) */
    uint8_t codec;            /* of the audio connection, 0 none */
    bool esco;
    uint8_t call;             /* as SOFTBR_VOICE_EVT_CALL */
    uint8_t other_call;       /* as SOFTBR_VOICE_EVT_OTHER_CALL */
    uint8_t peer_addr[6];
    uint8_t local_addr[6];    /* ours (little-endian: [5] is the most significant byte) */
    uint32_t packets_rx, packets_lost, packets_tx, tx_dropped;
    uint32_t frames_concealed; /* mSBC frames (or CVSD packets) lost or damaged, concealed */
    uint32_t samples_out;
    uint32_t usb_dropped;      /* USB blocks the port could not take */
    uint32_t rx_overflow;      /* packets the audio task was too late for */
    uint32_t rx_late;          /* packets dropped unplayed: the audio task was more than 6 behind (short of time) */
    uint32_t codec_us;         /* time spent in the codecs and the concealment (callbacks not counted), us; wraps */
    uint32_t codec_min_us;     /* the same for one packet each way, the least of the last 256 (no interruptions) */
    struct {                   /* the controller's counters of the audio link (since it started, as of the last second) */
        uint32_t instances, rx_ok, rx_window, rx_bad, rx_none;
        uint32_t tx, tx_retx, tx_acked, missed, underruns, overruns;
        uint32_t miss_late, miss_busy, miss_refused; /* why instances were missed: too near, taken, refused */
        uint32_t yielded;      /* central on the ESP32-C3/S3: instances given to the ACL */
        uint32_t lead_us;      /* peripheral: the lead of its last instance */
        /* ACL next to voice: central, pairs sent in the first and the second free central slot of an instance;
         * peripheral, its exchanges there; and the central's packets heard there */
        uint32_t acl_first, acl_second, acl_heard_first, acl_heard_second;
    } air;
    struct {                   /* softbr_voice_set_test, and what LMP had to do on this link */
        uint32_t echo_tx, echo_rx, echo_bytes; /* L2CAP echo requests sent, answers, their bytes */
        uint32_t hop_maps;     /* the test's hop maps sent */
        uint8_t  sco_fallbacks; /* SCO asked for after eSCO failed (CVSD) */
        uint8_t  add_fails;    /* audio links the controller refused after LMP agreed */
        bool     acl_second;   /* the audio link runs with acl_second */
    } test;
} softbr_voice_status_t;

/* Tests, all off by default (a bench, not a product). acl_second: as the central, the ACL goes in the second free
 * central slot of an instance only, as a central of another make may do, from the next audio connection on (an
 * ESP32-C3/S3 central then loses two instances for each ACL exchange instead of one). echo_bytes: L2CAP echo requests
 * of 1..120 bytes, echo_in_flight of them unanswered at most, a load for the ACL next to voice. hop_flip_s: as the
 * central, while audio is up, a new hop map every this many seconds (every channel; 20 to 58 left out; the even ones),
 * the adaptive map waiting meanwhile. NULL turns them off. Needs SOFTBR_DIAG. */
typedef struct {
    bool acl_second;
    uint8_t echo_bytes;
    uint8_t echo_in_flight;
    uint16_t hop_flip_s;
} softbr_voice_test_t;
esp_err_t softbr_voice_set_test(const softbr_voice_test_t *t);

/* Starts the radio, Soft-BR and the host as a voice device, or adds calls to the source or the sink that runs (above).
 * Not from a callback. After a failure it can be called again; alone it then goes on where it failed, with the
 * configuration of the first call once the voice side was made. ESP_ERR_INVALID_STATE: it runs already, the source or
 * the sink did not start, or there is a link. ESP_ERR_INVALID_ARG: the side does not go with the music's (a source
 * takes SOFTBR_VOICE_AG, a sink SOFTBR_VOICE_HF). ESP_ERR_NOT_SUPPORTED: something that is not built in. */
esp_err_t softbr_voice_init(const softbr_voice_config_t *cfg);
void softbr_voice_set_event_cb(softbr_voice_event_cb_t cb, void *ctx);
void softbr_voice_set_mic_cb(softbr_voice_mic_cb_t cb, void *ctx);
void softbr_voice_set_speaker_cb(softbr_voice_speaker_cb_t cb, void *ctx);

/* Found by other devices and taken from them (without voice on the ESP32-C3 and S3, see above). A new device can pair
 * only while discoverable is on, and pairing asks nobody: leave it off outside a pairing window, or anyone in range can
 * open the microphone. Needs SOFTBR_INCOMING. */
esp_err_t softbr_voice_set_scan(bool discoverable, bool connectable);
/* Page the device and set the link up (blocks up to about 30 s); the service level connection follows by itself
 * (SOFTBR_VOICE_EVT_CONNECTED). ESP_ERR_INVALID_STATE: a device has connected to us before or during the attempt;
 * that link stays. */
esp_err_t softbr_voice_connect_addr(const uint8_t addr[6]);
esp_err_t softbr_voice_connect_last(void);
esp_err_t softbr_voice_disconnect(void);
/* From another task: ends a connect that runs right now; it returns ESP_ERR_NOT_FINISHED (softbr_a2dp_cancel). */
esp_err_t softbr_voice_cancel(void);

/* The audio connection: on (AG: codec negotiation, then the link; HF: asks the AG) or off. */
esp_err_t softbr_voice_audio(bool on);
/* AG: an incoming call that rings until answered (number may be NULL), an outgoing one, answered, ended. HF: answer,
 * hang up or refuse. HS: softbr_voice_answer presses the button. softbr_voice_ring and softbr_voice_dial need
 * SOFTBR_VOICE_GATEWAY. With SOFTBR_VOICE_CALL_OPTIONS a second call may come or be dialled while one is active: a
 * ringing one waits, a dialled one puts the first on hold, and answering takes the waiting one. */
esp_err_t softbr_voice_ring(const char *number);
esp_err_t softbr_voice_dial(void);
esp_err_t softbr_voice_answer(void);
esp_err_t softbr_voice_hangup(void);
/* HF: ask the phone to call this number, NULL: the last one again (SOFTBR_VOICE_EVT_CALL when it does). Needs
 * SOFTBR_VOICE_HANDS_FREE. */
esp_err_t softbr_voice_dial_number(const char *number);
/* Gains 0..15 (AG: told to the HF; HF: told to the AG). */
esp_err_t softbr_voice_set_gains(uint8_t speaker, uint8_t mic);

/* These need SOFTBR_VOICE_CALL_OPTIONS. They return before anything went out: what cannot be done now (a swap without
 * calls) or what the peer refuses brings no event. ESP_ERR_NO_MEM: too much waits to be sent, try again. */
esp_err_t softbr_voice_calls(softbr_voice_calls_t what);
/* The call that rings, with no other one next to it: on hold instead of answered, by either side; the caller waits
 * ("response and hold"; few phones have it, others refuse). SOFTBR_VOICE_EVT_CALL says 5 once it is. softbr_voice_answer
 * takes the call then, softbr_voice_hangup ends it. */
esp_err_t softbr_voice_hold_ringing(void);
/* A number for a voice tag. HF: asks the phone, if it has such numbers. AG: the answer to a headset that asks: 23
 * characters of "0123456789*#+ABCD" at most, NULL: none. */
esp_err_t softbr_voice_ask_tag_number(void);
esp_err_t softbr_voice_tag_number(const char *number);
/* HF: tones ("0123456789*#ABCD", up to 16 at once) for the active call, one after the other. */
esp_err_t softbr_voice_tones(const char *tones);
/* Voice recognition on or off. HF: asks the phone, whose audio connection comes with it; on again while it runs: the
 * user wants to speak now, the assistant stops talking (with phones that tell its state). */
esp_err_t softbr_voice_assistant(bool on);
/* AG with assistant_status, while it runs: what the assistant does (SOFTBR_VOICE_ASSISTANT_*), and the texts of what it
 * heard and says for the headset's display (SOFTBR_VOICE_TEXT_MAX bytes at most; double quotes become single ones).
 * ESP_ERR_NO_MEM: the last text has not gone yet, a matter of ms. */
esp_err_t softbr_voice_assistant_state(unsigned state);
esp_err_t softbr_voice_assistant_text(uint16_t id, softbr_voice_text_t kind, softbr_voice_text_op_t op, const char *text);
/* HF: our battery for the phone's display; at any time, told again with every connection. */
esp_err_t softbr_voice_set_battery(uint8_t percent);
/* HF: a helmet's or a car's safety mode for the phone, in the same way; not told before the first call. */
esp_err_t softbr_voice_set_safety(bool on);
/* AG: an indicator the headset may show; at any time (at the start: service, full signal, full battery). */
esp_err_t softbr_voice_set_indicator(softbr_voice_indicator_t which, uint8_t level);

void softbr_voice_get_status(softbr_voice_status_t *out);

#ifdef __cplusplus
}
#endif
