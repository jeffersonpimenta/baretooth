/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* Additional permission under AGPL section 7: see ADDITIONAL-PERMISSION.md */
/*
 * What is built in. Everything is but the role switch, Secure Connections, AAC, browsing and cover art, unless a switch here says otherwise: with
 * ESP-IDF in menuconfig ("BareTooth" > "Features"; the component's CMakeLists.txt turns CONFIG_SOFTBR_... into these), with PlatformIO as
 * -DSOFTBR_WITH_...=0 or 1 in build_flags. A function of the public API whose feature is off does not exist: a program
 * that calls it does not link. What each switch saves is in docs/options.md.
 */
#pragma once

/* Roles */
#ifndef SOFTBR_WITH_SOURCE
#define SOFTBR_WITH_SOURCE 1     /* softbr_a2dp.h: play to headphones and speakers */
#endif
#ifndef SOFTBR_WITH_SINK
#ifdef BTC_SINK
#define SOFTBR_WITH_SINK BTC_SINK /* its name before 0.3 */
#else
#define SOFTBR_WITH_SINK 1       /* softbr_a2dp_sink.h: be a speaker */
#endif
#endif
#ifndef SOFTBR_WITH_VOICE
#define SOFTBR_WITH_VOICE 1      /* softbr_voice.h: calls, SCO and eSCO */
#endif

/* The link */
#ifndef SOFTBR_WITH_INCOMING
#define SOFTBR_WITH_INCOMING 1   /* be found and connected to (the peripheral role); off: only connect out */
#endif
#ifndef SOFTBR_WITH_ROLE_SWITCH
#define SOFTBR_WITH_ROLE_SWITCH 0 /* swap the central and the peripheral role with a device; off by default */
#endif
#ifndef SOFTBR_WITH_SCAN
#define SOFTBR_WITH_SCAN 1       /* search for devices; off: connect by address or to the device used last */
#endif
#ifndef SOFTBR_WITH_EIR
#define SOFTBR_WITH_EIR (SOFTBR_WITH_SCAN || SOFTBR_WITH_INCOMING) /* names and services in a search (extended inquiry response) */
#endif
#ifndef SOFTBR_WITH_BONDS
#define SOFTBR_WITH_BONDS 1      /* keep pairings in flash; off: they last until the restart */
#endif
#ifndef SOFTBR_WITH_PIN
#define SOFTBR_WITH_PIN 1        /* pairing with a PIN, for devices from before Bluetooth 2.1 */
#endif
#ifndef SOFTBR_WITH_PAIRING_CONFIRM
#define SOFTBR_WITH_PAIRING_CONFIRM 1 /* the user's yes to a pairing, with a number to compare (softbr_a2dp_set_pairing) */
#endif
#ifndef SOFTBR_WITH_OOB
#define SOFTBR_WITH_OOB 0        /* pairing with data passed another way, such as NFC (softbr_a2dp_oob_create); off by default */
#endif
#ifndef SOFTBR_WITH_SECURE_CONNECTIONS
#define SOFTBR_WITH_SECURE_CONNECTIONS 0 /* pair with P-256 and encrypt with AES-CCM, with devices that can; off by default */
#endif
#ifndef SOFTBR_WITH_SNIFF
#define SOFTBR_WITH_SNIFF 1      /* sniff mode: both devices meet only now and then while nothing plays */
#endif
#ifndef SOFTBR_WITH_HOP_MAP
#define SOFTBR_WITH_HOP_MAP 1    /* leave out the channels a Wi-Fi network nearby disturbs */
#endif

/* Audio */
#ifndef SOFTBR_WITH_AVRCP
#define SOFTBR_WITH_AVRCP 1      /* buttons and volume */
#endif
#ifndef SOFTBR_WITH_TRACK_INFO
#define SOFTBR_WITH_TRACK_INFO SOFTBR_WITH_AVRCP /* title, position, repeat and shuffle, battery, over AVRCP */
#endif
#ifndef SOFTBR_WITH_BROWSING
#define SOFTBR_WITH_BROWSING 0   /* the folders and tracks of a player, over AVRCP (softbr_a2dp_set_library); off by default */
#endif
#ifndef SOFTBR_WITH_COVER_ART
#define SOFTBR_WITH_COVER_ART 0  /* the picture of the track that plays, over AVRCP (softbr_a2dp_set_cover); off by default */
#endif
#ifndef SOFTBR_WITH_SBC_INPUT
#define SOFTBR_WITH_SBC_INPUT 1  /* softbr_a2dp_write_sbc: play stored SBC */
#endif
#ifndef SOFTBR_WITH_AAC
#define SOFTBR_WITH_AAC 0        /* softbr_a2dp_write_aac: play AAC files as they are, to headphones that take AAC */
#endif
#ifndef SOFTBR_WITH_32K
#define SOFTBR_WITH_32K 1        /* streams at 32 kHz (softbr_a2dp_set_sample_rate) and their low-pass filter */
#endif
#ifndef SOFTBR_WITH_I2S
#define SOFTBR_WITH_I2S 1   /* the sink's and voice's own I2S output; off: their callbacks only */
#endif
#ifndef SOFTBR_WITH_USB_PCM
#define SOFTBR_WITH_USB_PCM 1   /* the sink's and voice's PCM over the USB serial port, for a computer to record */
#endif

/* Calls */
#ifndef SOFTBR_WITH_HANDS_FREE
#define SOFTBR_WITH_HANDS_FREE SOFTBR_WITH_VOICE /* be the headset (HFP hands-free unit, HSP headset) */
#endif
#ifndef SOFTBR_WITH_GATEWAY
#define SOFTBR_WITH_GATEWAY SOFTBR_WITH_VOICE    /* be the phone (HFP and HSP audio gateway) */
#endif
#ifndef SOFTBR_WITH_CALL_OPTIONS
#define SOFTBR_WITH_CALL_OPTIONS SOFTBR_WITH_VOICE /* a second call, DTMF, voice recognition, battery, in-band ring */
#endif
#ifndef SOFTBR_WITH_MSBC
#define SOFTBR_WITH_MSBC SOFTBR_WITH_VOICE       /* wideband speech; off: CVSD only */
#endif

/* Development */
#ifndef SOFTBR_WITH_DIAG
#define SOFTBR_WITH_DIAG 1       /* softbr_a2dp_diag_text and the protocol traces behind it */
#endif

#if !SOFTBR_WITH_SOURCE && !SOFTBR_WITH_SINK && !SOFTBR_WITH_VOICE
#error "softbr_a2dp: turn on at least one of the source, the sink and voice"
#endif
#if SOFTBR_WITH_AAC && !SOFTBR_WITH_SOURCE
#error "softbr_a2dp: SOFTBR_WITH_AAC needs SOFTBR_WITH_SOURCE"
#endif
#if SOFTBR_WITH_TRACK_INFO && !SOFTBR_WITH_AVRCP
#error "softbr_a2dp: SOFTBR_WITH_TRACK_INFO needs SOFTBR_WITH_AVRCP"
#endif
#if SOFTBR_WITH_BROWSING && !SOFTBR_WITH_TRACK_INFO
#error "softbr_a2dp: SOFTBR_WITH_BROWSING needs SOFTBR_WITH_TRACK_INFO"
#endif
#if SOFTBR_WITH_COVER_ART && !SOFTBR_WITH_TRACK_INFO
#error "softbr_a2dp: SOFTBR_WITH_COVER_ART needs SOFTBR_WITH_TRACK_INFO"
#endif
/* Not a switch: L2CAP's enhanced retransmission mode (btc_ertm.h), which those two are over */
#define SOFTBR_WITH_ERTM (SOFTBR_WITH_BROWSING || SOFTBR_WITH_COVER_ART)
#if SOFTBR_WITH_EIR && !SOFTBR_WITH_SCAN && !SOFTBR_WITH_INCOMING
#error "softbr_a2dp: SOFTBR_WITH_EIR needs SOFTBR_WITH_SCAN or SOFTBR_WITH_INCOMING"
#endif
#if SOFTBR_WITH_ROLE_SWITCH && !SOFTBR_WITH_INCOMING
#error "softbr_a2dp: SOFTBR_WITH_ROLE_SWITCH needs SOFTBR_WITH_INCOMING"
#endif
#if SOFTBR_WITH_VOICE && !SOFTBR_WITH_HANDS_FREE && !SOFTBR_WITH_GATEWAY
#error "softbr_a2dp: voice needs the hands-free side, the gateway side or both"
#endif
#if !SOFTBR_WITH_VOICE && \
    (SOFTBR_WITH_HANDS_FREE || SOFTBR_WITH_GATEWAY || SOFTBR_WITH_MSBC || SOFTBR_WITH_CALL_OPTIONS)
#error "softbr_a2dp: SOFTBR_WITH_HANDS_FREE, _GATEWAY, _MSBC and _CALL_OPTIONS need SOFTBR_WITH_VOICE"
#endif

#include "softbr_memory.h"
