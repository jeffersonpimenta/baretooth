/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* Additional permission under AGPL section 7: see ADDITIONAL-PERMISSION.md */
/*
 * How much RAM the library takes. SOFTBR_MEMORY_LOW 1 (menuconfig "BareTooth" > "Memory", or -DSOFTBR_MEMORY_LOW=1)
 * sets the smaller sizes below; each can also be defined by itself, in either case. The standard sizes are next to the
 * code that uses them. What each one trades is in docs/options.md ("Memory").
 */
#pragma once

#ifdef ESP_PLATFORM
#include "sdkconfig.h" /* the chip */
#endif

#ifndef SOFTBR_MEMORY_LOW
#define SOFTBR_MEMORY_LOW 0
#endif

#if SOFTBR_MEMORY_LOW
#ifndef BR_E0_START_IN_IRAM
#define BR_E0_START_IN_IRAM 0         /* 1.3 KB: the interrupt cannot start a key stream then (br_slave.c) */
#endif
#ifndef BR_HOT_IN_IRAM
#define BR_HOT_IN_IRAM 0              /* the central's code from an answer to the next packet runs from flash (br_fast.h) */
#endif
#ifndef BTC_MEDIA_AHEAD_MS
#define BTC_MEDIA_AHEAD_MS 100u       /* SBC encoded ahead into the media queue */
#endif
#ifndef BTC_PCM_RING_FRAMES
#if SOFTBR_WITH_AAC
#define BTC_PCM_RING_FRAMES 3328u     /* AAC holds access units in the ring: 8 of the largest */
#else
#define BTC_PCM_RING_FRAMES 1024u     /* 23 ms at 44.1 kHz; ahead packets hold the rest */
#endif
#endif
#ifndef BTC_MEDIA_QUEUE_DEPTH
#define BTC_MEDIA_QUEUE_DEPTH 16u     /* 100 ms ahead plus at least 4 slots for the link */
#endif
#ifndef BTC_RX_RING_BYTES
#if SOFTBR_WITH_SINK || SOFTBR_WITH_VOICE
#define BTC_RX_RING_BYTES 10240u      /* a sink's media packets come through it */
#else
#define BTC_RX_RING_BYTES 2048u       /* a source gets signalling only */
#endif
#endif
#ifndef BR_ACL_TX_CREDITS
#define BR_ACL_TX_CREDITS 8u          /* 4 of music, 35 to 60 ms, and 4 of signalling; the media queue holds the rest */
#endif
#ifndef BTC_LMP_TRACE
#define BTC_LMP_TRACE 4u
#endif
#ifndef BTC_UPPER_TRACE
#define BTC_UPPER_TRACE 4u
#endif
#ifndef BTC_MAX_SCAN_DEVICES
#define BTC_MAX_SCAN_DEVICES 8
#endif
#ifndef SOFTBR_C3_EVT_Q_LEN
#define SOFTBR_C3_EVT_Q_LEN 10u       /* two pairs have at most 4 events in flight */
#endif
#ifndef BTC_EVT_STACK
#define BTC_EVT_STACK 8192
#endif
#ifndef BTC_SBC_STACK
#define BTC_SBC_STACK 8192
#endif
#endif /* SOFTBR_MEMORY_LOW */

#ifndef BR_E0_START_IN_IRAM
#define BR_E0_START_IN_IRAM 1
#endif
#ifndef BR_HOT_IN_IRAM
#define BR_HOT_IN_IRAM 1
#endif
