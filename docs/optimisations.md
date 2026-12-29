# Optimisations

These are the optimisations made in BareTooth to run Bluetooth Classic Basic Rate (BR) audio (A2DP source and sink, AVRCP) on BLE-only ESP32-C3, ESP32-S3, and ESP32-C6 radios. They cut CPU time, memory, air time, or latency, or make the link more reliable. It is the companion to `docs/hardware-hacks.md`, which records chip, controller, and protocol workarounds; entries that also appear there as workarounds are included here for their performance or capacity side and linked by number and title. Measurements come from the repository's documentation, source comments, commit history, and measurements made in earlier versions of the code; where sources disagree, both figures are given.

Evidence tags used throughout (matching `docs/hardware-hacks.md`):
- **hardware measured**: observed directly on real boards or SDR captures (ESP-SDR was used solely as an external over-the-air capture tool).
- **simulator only**: tested in the host-side simulators (`host/sim_c3.c`, `sim_br.c`, `sim_duplex.c`) or host unit tests.
- **static analysis only**: read from ROM or static library disassembly (`docs/re/`); needs a hardware probe to confirm.

## Index

- [Radio timing](#radio-timing)
  - [1. Interrupt-time packet decode and prebuilt peripheral replies](#1-interrupt-time-packet-decode-and-prebuilt-peripheral-replies)
  - [2. Prebuilding the next peripheral packet for immediate ACK replies](#2-prebuilding-the-next-peripheral-packet-for-immediate-ack-replies)
  - [3. C6 TX-ready bit armed from header peek before full decode](#3-c6-tx-ready-bit-armed-from-header-peek-before-full-decode)
  - [4. C6 early-look timer and receive cut for mixed and oversized windows](#4-c6-early-look-timer-and-receive-cut-for-mixed-and-oversized-windows)
  - [5. C6 immediate retirement of unused answer items](#5-c6-immediate-retirement-of-unused-answer-items)
  - [6. C6 lowered reply insert limit and calibrated 91 us scheduler lead](#6-c6-lowered-reply-insert-limit-and-calibrated-91-us-scheduler-lead)
  - [7. C3/S3 arbiter lead shortened from 1587 us to 872 us (rwip_prog_delay = 1)](#7-c3s3-arbiter-lead-shortened-from-1587-us-to-872-us-rwip_prog_delay--1)
  - [8. C3/S3 immediate abort on RX interrupt and short RXWINSZ search](#8-c3s3-immediate-abort-on-rx-interrupt-and-short-rxwinsz-search)
  - [9. Byte-at-a-time CRC-16 and whitening lookup tables](#9-byte-at-a-time-crc-16-and-whitening-lookup-tables)
  - [10. Adaptive slot-build allowance and ready-keystream fast slot pick (fast_pick, M3)](#10-adaptive-slot-build-allowance-and-ready-keystream-fast-slot-pick-fast_pick-m3)
  - [11. Central quick-polling after peripheral data and idle POLL sleep](#11-central-quick-polling-after-peripheral-data-and-idle-poll-sleep)
  - [70. The radio path's code in RAM (BR_HOT_IN_IRAM)](#70-the-radio-paths-code-in-ram-br_hot_in_iram)
  - [72. C3/S3 central: the next packet planned 290 us ahead instead of 872](#72-c3s3-central-the-next-packet-planned-290-us-ahead-instead-of-872)
  - [74. Short answers read without the general decoder](#74-short-answers-read-without-the-general-decoder)
  - [77. Checks, whitening and hopping by words](#77-checks-whitening-and-hopping-by-words)
- [Receive throughput](#receive-throughput)
  - [12. Derived BD_ADDR with two length bytes in the LAP for 3-slot reception](#12-derived-bd_addr-with-two-length-bytes-in-the-lap-for-3-slot-reception)
  - [13. Per-central access-address offset selection and byte-wise reframing](#13-per-central-access-address-offset-selection-and-byte-wise-reframing)
  - [14. On-demand 3-slot central RX windows (BR_RX_LONG_HOLD_US)](#14-on-demand-3-slot-central-rx-windows-br_rx_long_hold_us)
  - [15. Adaptive Frequency Hopping channel avoidance (btc_afh.h)](#15-adaptive-frequency-hopping-channel-avoidance-btc_afhh)
- [Crypto](#crypto)
  - [16. Byte-at-a-time 32-bit E0 stream cipher with two-step combiner table](#16-byte-at-a-time-32-bit-e0-stream-cipher-with-two-step-combiner-table)
  - [17. IRAM local-variable E0 keystream loop with bit-spread table (e0_run)](#17-iram-local-variable-e0-keystream-loop-with-bit-spread-table-e0_run)
  - [18. TX and RX E0 keystream precomputation while a pair is on air (ks_ahead, M1)](#18-tx-and-rx-e0-keystream-precomputation-while-a-pair-is-on-air-ks_ahead-m1)
  - [73. The key stream made ahead is for a packet that did not have to wait](#73-the-key-stream-made-ahead-is-for-a-packet-that-did-not-have-to-wait)
  - [75. E0 with 1.6 KB of tables, always in RAM](#75-e0-with-16-kb-of-tables-always-in-ram)
  - [78. Key streams only for packets that come](#78-key-streams-only-for-packets-that-come)
  - [19. Single E0 keystream shared across both prebuilt peripheral replies](#19-single-e0-keystream-shared-across-both-prebuilt-peripheral-replies)
- [Audio coding](#audio-coding)
  - [20. Fixed-point integer SBC encoder (SBC_ENC_FIXED) and optional IRAM placement](#20-fixed-point-integer-sbc-encoder-sbc_enc_fixed-and-optional-iram-placement)
  - [21. Mono-on-stereo single-channel analysis filterbank shortcut](#21-mono-on-stereo-single-channel-analysis-filterbank-shortcut)
  - [22. DH3-aligned SBC frame packing and adaptive top-of-step bitpool control](#22-dh3-aligned-sbc-frame-packing-and-adaptive-top-of-step-bitpool-control)
  - [71. 3-slot packets filled to the last byte (183 instead of 168)](#71-3-slot-packets-filled-to-the-last-byte-183-instead-of-168)
  - [76. The last step of the bitrate: a limit of 88 % instead of 85](#76-the-last-step-of-the-bitrate-a-limit-of-88--instead-of-85)
  - [23. Host-side A2DP source media queue for peer absences](#23-host-side-a2dp-source-media-queue-for-peer-absences)
  - [24. Subband-domain stored-SBC transcoding (sbc_transcode_frame)](#24-subband-domain-stored-sbc-transcoding-sbc_transcode_frame)
  - [25. 32 kHz streaming option with symmetric Q15 anti-aliasing low-pass](#25-32-khz-streaming-option-with-symmetric-q15-anti-aliasing-low-pass)
  - [26. Integer sine lookup table in a2dp_tone](#26-integer-sine-lookup-table-in-a2dp_tone)
  - [27. Vendored integer OI SBC decoder with zero-heap state and configurable filter history](#27-vendored-integer-oi-sbc-decoder-with-zero-heap-state-and-configurable-filter-history)
  - [62. Browsing in the gaps of the music](#62-browsing-in-the-gaps-of-the-music)
  - [63. The bitrate of a stream's first seconds](#63-the-bitrate-of-a-streams-first-seconds)
  - [65. A link that stands still is not a slow link](#65-a-link-that-stands-still-is-not-a-slow-link)
  - [67. A source that is the peripheral asks how many of its answers were empty](#67-a-source-that-is-the-peripheral-asks-how-many-of-its-answers-were-empty)
  - [68. Sound that waits is kept encoded (BTC_MEDIA_AHEAD_MS)](#68-sound-that-waits-is-kept-encoded-btc_media_ahead_ms)
- [Sink buffering and output](#sink-buffering-and-output)
  - [28. Sink jitter buffer with linear-interpolation drift correction](#28-sink-jitter-buffer-with-linear-interpolation-drift-correction)
  - [79. PCM copied in runs](#79-pcm-copied-in-runs)
  - [29. Split decode/output locking and I2S DMA buffering in the sink runtime](#29-split-decodeoutput-locking-and-i2s-dma-buffering-in-the-sink-runtime)
  - [30. CRC-framed sink USB PCM output with 4-bit nibble CRC table](#30-crc-framed-sink-usb-pcm-output-with-4-bit-nibble-crc-table)
  - [31. Credit-paced USB-Serial-JTAG PCM intake in a2dp_wav](#31-credit-paced-usb-serial-jtag-pcm-intake-in-a2dp_wav)
- [Paging and connection setup](#paging-and-connection-setup)
  - [32. Speculative N=1 FHS with 250 us page-answer windows (spec_fhs, fast_win_us)](#32-speculative-n1-fhs-with-250-us-page-answer-windows-spec_fhs-fast_win_us)
  - [33. Page lookahead pipelining (page_ahead, M2)](#33-page-lookahead-pipelining-page_ahead-m2)
  - [34. Adaptive speculative FHS with train-position focus (spec_adaptive)](#34-adaptive-speculative-fhs-with-train-position-focus-spec_adaptive)
  - [35. Speculative-FHS alias detection and suspension (spec_suspended, M5)](#35-speculative-fhs-alias-detection-and-suspension-spec_suspended-m5)
  - [36. Centred page subtrain ordering around CLKE[16:12]](#36-centred-page-subtrain-ordering-around-clke1612)
  - [37. C3/S3 multi-pair radio pool (CONFIG_SOFTBR_RW_POOL_PAIRS)](#37-c3s3-multi-pair-radio-pool-config_softbr_rw_pool_pairs)
  - [38. Peripheral ID-window early end at length byte and slot-grid fallback](#38-peripheral-id-window-early-end-at-length-byte-and-slot-grid-fallback)
  - [60. A search that finds a device in a tenth of the time](#60-a-search-that-finds-a-device-in-a-tenth-of-the-time)
- [Power](#power)
  - [61. Sniff mode: an idle link meets twice a second](#61-sniff-mode-an-idle-link-meets-twice-a-second)
- [Memory and build](#memory-and-build)
  - [39. Generated flash-resident lookup tables (BR_CONST_TABLES, gen_br_tables.c)](#39-generated-flash-resident-lookup-tables-br_const_tables-gen_br_tablesc)
  - [40. IRAM placement of hot radio code, interrupts, and earlier C3 linker-fragment trial](#40-iram-placement-of-hot-radio-code-interrupts-and-earlier-c3-linker-fragment-trial)
  - [69. C3/S3: the controller's BLE code in flash, and room for one BLE activity](#69-c3s3-the-controllers-ble-code-in-flash-and-room-for-one-ble-activity)
  - [41. Role-conditional compilation, split heap allocations, and on-demand engine storage](#41-role-conditional-compilation-split-heap-allocations-and-on-demand-engine-storage)
  - [42. Spec worst-case buffer sizing rules and low-RAM build overrides](#42-spec-worst-case-buffer-sizing-rules-and-low-ram-build-overrides)
  - [43. RAM-cached asynchronous NVS bond store](#43-ram-cached-asynchronous-nvs-bond-store)
  - [44. Performance compiler flags and full CPU frequency](#44-performance-compiler-flags-and-full-cpu-frequency)
- [Test tooling](#test-tooling)
  - [45. Targeted -O2 and unsanitised builds for long host tests and LAP sweeps](#45-targeted--o2-and-unsanitised-builds-for-long-host-tests-and-lap-sweeps)
  - [46. Single 5-smooth FFT channeliser and cached GFSK templates in br_sniff](#46-single-5-smooth-fft-channeliser-and-cached-gfsk-templates-in-br_sniff)
  - [47. Dense-link AFH test mode (A2DP_TONE_DENSE) for narrow-band SDR captures](#47-dense-link-afh-test-mode-a2dp_tone_dense-for-narrow-band-sdr-captures)
  - [48. Stage-focused simulator shortcuts and scaled E0 cross-checks](#48-stage-focused-simulator-shortcuts-and-scaled-e0-cross-checks)
- [Voice](#voice)
  - [49. The ACL's turn before the next voice instance (br_sco_fill_after_acl)](#49-the-acls-turn-before-the-next-voice-instance-br_sco_fill_after_acl)
  - [50. Voice packets decoded in the radio interrupt with both answers built beforehand (peripheral)](#50-voice-packets-decoded-in-the-radio-interrupt-with-both-answers-built-beforehand-peripheral)
  - [51. Concealment pitch search at 16 kHz on every other lag, then the best one's neighbours](#51-concealment-pitch-search-at-16-khz-on-every-other-lag-then-the-best-ones-neighbours)
  - [52. CVSD in 32 bits, the decimator's symmetric taps folded](#52-cvsd-in-32-bits-the-decimators-symmetric-taps-folded)
  - [53. The voice audio task drops what it is too late for and never takes the whole chip](#53-the-voice-audio-task-drops-what-it-is-too-late-for-and-never-takes-the-whole-chip)
  - [54. The central's voice pairs as the hop map's channel statistics](#54-the-centrals-voice-pairs-as-the-hop-maps-channel-statistics)
  - [55. C3/S3 central: half the voice cost of an instance given to the ACL](#55-c3s3-central-half-the-voice-cost-of-an-instance-given-to-the-acl)
  - [56. The CVSD loops and taps in RAM](#56-the-cvsd-loops-and-taps-in-ram)
- [C3 peripheral](#c3-peripheral)
  - [57. C3/S3 answer queued from the central's header, its bytes written while it goes](#57-c3s3-answer-queued-from-the-centrals-header-its-bytes-written-while-it-goes)
  - [58. C3/S3 answers padded to the length byte: one length for every 1-slot answer](#58-c3s3-answers-padded-to-the-length-byte-one-length-for-every-1-slot-answer)
  - [59. Peripheral: a listening grid that cannot settle on the central's unused slots](#59-peripheral-a-listening-grid-that-cannot-settle-on-the-centrals-unused-slots)
  - [64. Peripheral: the key streams of the next exchange, made while this one is on the air](#64-peripheral-the-key-streams-of-the-next-exchange-made-while-this-one-is-on-the-air)
  - [66. C3 peripheral: windows planned 300 us ahead instead of 872](#66-c3-peripheral-windows-planned-300-us-ahead-instead-of-872)
  - [80. C3 peripheral: the next slot at once after a refused window](#80-c3-peripheral-the-next-slot-at-once-after-a-refused-window)
- [Ideas not yet done](#ideas-not-yet-done)

---

## Radio timing

### 1. Interrupt-time packet decode and prebuilt peripheral replies
- **Chips**: all (engine); C6 (hardware radio path)
- **Cost before**: A Classic peripheral must transmit its answer 625 us after the start of the central's packet (about 250 us after a full 1-slot packet ends, and 176 us after a C6 reception ends at L = 46). ARQN depends on the received CRC. Building, whitening, and ciphering a full reply packet takes longer than that budget, and waking the link-layer task adds further delay.
- **What was done**: Before every receive slot, `sl_link_arm()` prebuilds every candidate reply (in-flight data, NULL, and next data, for both 1-slot and 3-slot answer positions) and `br_fast_rx_prepare()` precomputes `hdr_white` (18 bits), `crc_init`, and `mask[BR_FAST_BODY_MAX]` (whitening XOR E0 keystream). Inside the radio END interrupt (`phy_hook` -> `reply_on_end`), `br_engine_pick_reply()` decodes the packet with `br_fast_rx_decode()`, picks the prebuilt reply, and overwrites only its 8 header bytes via `br_fast_tx_set_header()` (`BR_FAST_HDR_BYTES = 8`). That decoder runs in `IRAM_ATTR` with the checks and codes of `br_bits.h` (entry 77; until 2026-12-28 a nibble CRC table) and the (15,10) 2/3 FEC tables `br_fec23_low`/`br_fec23_high`/`br_fec23_wrong` in `DRAM_ATTR`. On C6, the reply TX item is already queued behind RX with `ls[5]` bit 26 clear and armed in place (see hardware-hacks.md #65 "C6 END interrupt from the first hook of the controller's radio interrupt" and #66 "C6 answer items queued without the TX-ready bit and armed from the END interrupt").
- **Effect**: On an ESP32-C6 peripheral against an ESP32-C3 central, the longest END interrupt was 18 us for 1-slot packets in a 280 s run (48,362 packets heard and answered, 0 late, answers on air at 625 + 0.28 us, sd 0.74 us across 136 exchanges). In a 10-minute audio run, the longest END interrupt was 22 us (1-slot) and 50 us (3-slot), with 107,113 of 107,114 answered, 1 late, and 3-slot answers at 1875 + 0.06 us (sd 0.85 us across 20 exchanges). Host `test_fast_paths` checked equivalence with `br_air_extract_rx` and `br_air_build_packet_tx` over 20,000 random packets.
- **Evidence**: **hardware measured** (C6) and **simulator only** (`sim_duplex`, `test_fast_paths`); `docs/peripheral-role.md` ("The timing problem", "On the ESP32-C6", "3-slot packets into the C6").
- **Where**: `components/softbr_a2dp/third_party/softbr/br_ll/br_fast.h` `BR_ISR_CODE`, `BR_ISR_TABLE`, `br_pkt_has_crc()`, `br_pkt_slot_count()`, `br_fast_rx_prepare()`, `br_fast_rx_header()`, `br_fast_rx_decode()`, `br_fast_tx_set_header()`, `BR_FAST_BODY_MAX`, `components/softbr_a2dp/third_party/softbr/br_ll/br_fast.c` `br_fast_rx_prepare()`, `br_fast_rx_decode()`, `br_fast_tx_set_header()`, `components/softbr_a2dp/third_party/softbr/br_ll/br_slave.c` `sl_link_arm()`, `br_engine_pick_reply()`, `components/softbr_a2dp/third_party/softbr/c6/main/br_c6_radio.c` `reply_on_end()`, `phy_hook()`, `br_c6_schedule_rx_reply()`
- **Status**: in use

### 2. Prebuilding the next peripheral packet for immediate ACK replies
- **Chips**: all (engine); C6 (hardware radio path)
- **Cost before**: When the central acknowledged the peripheral's in-flight packet, the peripheral had no second packet built and answered with a NULL; a central with nothing to send then waited its POLL interval. In `sim_duplex`, peripheral-to-central throughput was limited to 157 kbit/s with 3-slot packets, 39 kbit/s with 1-slot packets, and 265 kbit/s both ways.
- **What was done**: `br_i_peek_next_acl()` inspects the LMP/ACL queues without mutating them and fills `x->next`. `sl_link_arm()` prebuilds that packet into `x->reply[i][2]` alongside the in-flight packet (`[0]`) and NULL (`[1]`). If the central's header carries `arqn = 1` and `flow = 1`, `br_engine_pick_reply()` transmits `x->reply[i][2]` immediately and `sl_link_done()` later commits the queue advance via `br_i_commit_next()`.
- **Effect**: In `sim_duplex`, throughput rose from 157 to 304 kbit/s (3-slot), 39 to 77 kbit/s (1-slot), and 265 to 466 kbit/s (both ways). On hardware, enabled clean 5-minute C6-peripheral-to-C3-central audio streaming at bitpool 28 (~200 kbit/s SBC, 0 dropped, 0 lost) with no NULLs interrupting the stream.
- **Evidence**: **hardware measured** (C6-to-C3 audio) and **simulator only** (`sim_duplex` before/after comparison); `docs/peripheral-role.md` ("The timing problem", "Simulator results", "3-slot packets into the C3").
- **Where**: `components/softbr_a2dp/third_party/softbr/br_ll/br_engine.c` `br_i_peek_next_acl()`, `br_i_commit_next()`, `components/softbr_a2dp/third_party/softbr/br_ll/br_slave.c` `sl_link_arm()`, `sl_link_done()`, `br_engine_pick_reply()`
- **Status**: in use

### 3. C6 TX-ready bit armed from header peek before full decode
- **Chips**: C6 (radio); all (engine helper)
- **Cost before**: After a 3-slot packet ends on the C6 (P + 1657 to P + 1713 us for L2 = 196..203), the answer TX item's word 2 reads `ls[5]` bit 26 (TX ready) at P + 1774 us, leaving 61 to 117 us. Full DH3/DM3 decode (header, 2/3 FEC, E0 mask, CRC) took up to 50 us, leaving little margin before word 2.
- **What was done**: Probe P3 established that the baseband reads `ls[5]` bit 26 at word 2 (41 us before the frame) while reading length and payload bytes as it transmits (even 40 us after frame start). `reply_on_end()` now calls `br_engine_peek()` first, which uses `br_fast_rx_header()` only to check sync word, HEC, `lt_addr`, and slot count. If an answer is due at the queued time, it sets `BR_LS5_TX_READY` immediately, then runs full `br_engine_pick_reply()` and `load_tx_packet()` (clearing the bit back if full decode declines to answer). See hardware-hacks.md #75 "C6 peripheral: the TX-ready bit set from the header, the packet written later".
- **Effect**: Header peek sets the TX-ready bit in 4 to 10 us instead of waiting up to 50 us. In a 10-minute C3-to-C6 audio run, 107,112 of 107,113 answers were armed in time (1 late).
- **Evidence**: **hardware measured**; `docs/hardware-hacks.md` #75; `docs/peripheral-role.md` ("3-slot packets into the C6"); `docs/re/c6-slave-timing.md` section 12 (P3).
- **Where**: `components/softbr_a2dp/third_party/softbr/br_ll/br_slave.c` `br_engine_peek()`, `components/softbr_a2dp/third_party/softbr/c6/main/br_c6_radio.c` `reply_on_end()`
- **Status**: in use

### 4. C6 early-look timer and receive cut for mixed and oversized windows
- **Chips**: C6
- **Cost before**: A 3-slot receive window stays open until P + 1700 us (or later when a foreign central's length byte exceeds 203), which passes a 1-slot packet's P + 625 us answer deadline and forces costly short/long window switches (one retransmission per switch). For oversized 3-slot windows (L > 203), restarting the timeline at the 3-slot answer was too late (1,040 late out of about 2,700 packets).
- **What was done**: A `gptimer` at radio-interrupt priority (`early_arm()` / `early_look()`, requiring `CONFIG_GPTIMER_ISR_IRAM_SAFE`) fires at `BR_EARLY_US = 385 us` after the expected start and reads bytes already landing in HP SRAM (probe P11: 5 us after each byte's last air bit). From the byte arrival edge, it infers the packet start `early_ts` to ~1 us. For a 1-slot packet (or an oversized 1-slot window), it runs `br_engine_pick_reply()` and restarts the timeline at the answer (`reply_move()`), ending reception early. Advertising `caps.answers_early` lets `br_slave.c` stay in long windows without switching. For an oversized 3-slot window (`s->cut`, L > 203), `early_look()` sets `BR_LS5_TX_READY` from the header peek and arms `cut_arm()` for `BR_CUT_US + BR_CUT_LAND_US + shift` (P + 1626 + 16 + k us). `cut_now()` then picks and loads the reply while the baseband preempts the running reception at the TX item (probe P14). See hardware-hacks.md #76 "C6 peripheral: the early look, for 1-slot packets in a 3-slot window" and #82 "Peripheral: the access address at an offset chosen for each central, and the cut".
- **Effect**: Early look ran in at most 31 to 32 us (answering both 1-slot packets seen in the 10-minute C3-to-C6 run without mode switches). The receive cut answered 2,051 of 2,051 3-slot packets with 0 late (max 81 us ISR work, 0 source drops over 16 s at forced k = 11 or 12) and 51,644 of 51,644 3-slot packets (1 late, 0 dropped/lost) in a 300 s foreign-LAP stream.
- **Evidence**: **hardware measured** and **simulator only** (`sim_duplex --c6 --foreign`); `docs/re/c6-slave-timing.md` ("Offsets of the access address and the cut"); `docs/peripheral-role.md` ("3-slot packets into the C6", "3-slot packets from any central").
- **Where**: `components/softbr_a2dp/third_party/softbr/c6/main/br_c6_radio.c` `BR_LAND_BASE_US`, `BR_CUT_US`, `BR_EARLY_US`, `br_c6_radio_caps()`, `early_arm()`, `early_look()`, `cut_arm()`, `cut_now()`, `components/softbr_a2dp/third_party/softbr/br_ll/br_slave.c` `sl_link_done()`
- **Status**: in use

### 5. C6 immediate retirement of unused answer items
- **Chips**: C6
- **Cost before**: After a long window with no answer (NULL, empty window, wrong address), the queued unarmed TX item waited at P + 1875 us across the next central slot, causing controller assertions within 25 s (`r_ble_lll_sched_check_remaining_entries` line 1714). After a 1-slot window whose reply item was sized for a 3-slot DH3 answer, leaving the unused TX item queued blocked the next central slot, so the C6 heard only every second central slot, which led to stalls of 0.5 s or more during C6-to-C3 streaming.
- **What was done**: In `reply_on_end()` (and `early_look()` / `cut_now()`), whenever no answer was armed after a long window or a > 625 us answer item, the ISR calls `reply_move(x, NULL, now + BR_REPLY_RETIRE_US)` (`BR_REPLY_RETIRE_US = 20 us`) to restart the timeline at the item as a brief empty item that finishes immediately. See hardware-hacks.md #77 "C6 peripheral: an answer item that is not needed is retired at once".
- **Effect**: Eliminated assertions (0 in 15 minutes of streaming vs 2 in 25 s before) and eliminated half-slot-skipping stalls (C6-to-C3 5-minute run: 60,176 central packets heard, all answered, 0 late).
- **Evidence**: **hardware measured**; `docs/hardware-hacks.md` #77; `docs/peripheral-role.md` ("3-slot packets into the C3").
- **Where**: `components/softbr_a2dp/third_party/softbr/c6/main/br_c6_radio.c` `BR_REPLY_RETIRE_US`, `reply_move()`, `reply_on_end()`, `early_look()`, `cut_now()`
- **Status**: in use

### 6. C6 lowered reply insert limit and calibrated 91 us scheduler lead
- **Chips**: C6
- **Cost before**: The C6 controller refused inserts <= 100 us ahead (`priv_config_opts + 44`), rejecting tight peripheral follow-up windows, while `sched_lead_us()` fell back to 192 us instead of the controller's true 91 us lead (41 us ramp + 50 us padding).
- **What was done**: `insert_close()` temporarily calls `r_priv_sdk_config_insert_proc_time_set(BR_REPLY_INSERT_US - 10u)` (30 us) around `r_ble_lll_sched_insert()` for reply RX items and restores `BR_STOCK_INSERT_US` (100 us) immediately afterwards, while the adapter enforces `BR_REPLY_INSERT_US = 40 us` locally. `sched_lead_us()` fallback was corrected from 192 us to 91 us. See hardware-hacks.md #26, #27, and #70 "C6 insert limit lowered for the one call of a reply item".
- **Effect**: Probe P1 confirmed `ble_lll_sched_env[0]` reads 91 us, normal inserts take 11 us (max 18 us), and lowering the limit to 10 us let 48 of 48 TX items queued 20 to 400 us ahead transmit on time.
- **Evidence**: **hardware measured**; `docs/re/c6-slave-timing.md` sections 3.1, 3.3, 12 (P1).
- **Where**: `components/softbr_a2dp/third_party/softbr/c6/main/br_c6_radio.c` `BR_INSERT_MIN_US`, `BR_STOCK_INSERT_US`, `BR_REPLY_INSERT_US`, `sched_lead_us()`, `insert_close()`, `insert_rx_item()`
- **Status**: in use

### 7. C3/S3 arbiter lead shortened from 1587 us to 872 us (rwip_prog_delay = 1)
- **Chips**: C3, S3 (hardware measured on C3 only)
- **Cost before**: RivieraWaves `r_sch_arb_insert()` refuses fixed-time items earlier than `now + rwip_prog_delay` half-slots + 500 us. At the default `rwip_prog_delay = 3` (1437.5 us) plus 150 us adapter margin (1587 us total), exchanges carrying a 3-slot peripheral answer stretched to 12 to 14 slots (~120 exchanges/s), so the source dropped to bitpool 10 and the sink lost 109 packets.
- **What was done**: `br_c3_radio_init()` sets `rwip_prog_delay = 1u` (its other consumers are BLE connection events, which do not run) and reduces `C3_ARB_MARGIN_US` from 150 us to 60 us. That gives a minimum lead of 812.5 + 60 = 872 us, leaving 312.5 us for the arbiter start callback to push the ET entry (which requires 175 us). See hardware-hacks.md #81 "C3/S3 arbiter lead 872 us instead of 1587 (`rwip_prog_delay` = 1)".
- **Effect**: On an ESP32-C3 central receiving 3-slot packets from an ESP32-C6 peripheral, exchanges tightened to 8 slots (5 ms: the next master packet went 7 slots after the answer in 59,215 of 59,266 pairs over 5 minutes). That supported ~290 kbit/s max DH3 payload (~200 kbit/s SBC at bitpool 28) with 0 refused items, 0 skipped items, and 0 baseband errors in 59,420 pairs.
- **Evidence**: **hardware measured** (C3); `docs/peripheral-role.md` ("3-slot packets into the C3").
- **Where**: `components/softbr_a2dp/port/rwbt/br_c3_radio.c` `C3_ARB_MARGIN_US`, `rwip_prog_delay`, `br_c3_radio_init()`
- **Status**: in use; a connection's packets go past the arbiter where that is too much (entry 72)

### 8. C3/S3 immediate abort on RX interrupt and short RXWINSZ search
- **Chips**: C3, S3 (hardware measured on C3 only)
- **Cost before**: A RivieraWaves format-29 RX item does not end when its packet finishes or when `RXWINSZ` expires; it stayed on air until aborted 40 us after the planned window end. On empty windows, the abort took effect only after the running `RXWINSZ` search finished (with `RXWINSZ = 1880 us`, an empty 3-slot window ended at 3,737 us, 1,897 us after the abort), which delayed the next master packet.
- **What was done**: In `c3_frm_cbk()` on `irq_type == 2` (RX packet in), the ISR pushes the received packet event to the engine immediately when >= 2 pool pairs are active (`s_pool_pairs >= 2 && s_alloc_pairs >= 2`) and triggers `end_tmr_now(slot_id)` instead of waiting for window end. In `setup_rx_slot_locked()`, connection answer windows (`max_len != 0 && !id_only`) program a short `CS_W_RXWINSZDEF` covering only the arrival uncertainty around the slot (`(C3_RX_EARLY_US + rx_sync_win_us + C3_RX_SYNC_TAIL_US + rx_shift + 1) / 2`, ~119 us for 1-slot/offset-8). See hardware-hacks.md #80 "C3/S3 receptions aborted when the packet is in, short searches".
- **Effect**: After a packet arrives (at P + 1724 us for a 3-slot packet), the format-29 item ends 34 us later (vs waiting for full window end). On empty 3-slot windows, shortening `RXWINSZ` from 1,880 us to 119 us reduced post-abort finish time from 1,897 us to 285 us (over at 2,125 us instead of 3,737 us, n = 1,798), while still receiving all 5,531 matched multi-slot packets whole.
- **Evidence**: **hardware measured** (C3); `docs/re/c3-slave-timing.md` section 9.
- **Where**: `components/softbr_a2dp/port/rwbt/br_c3_radio.c` `C3_RX_EARLY_US`, `C3_RX_SYNC_TAIL_US`, `c3_frm_cbk()`, `end_tmr_now()`, `setup_rx_slot_locked()`
- **Status**: in use

### 9. Byte-at-a-time CRC-16 and whitening lookup tables
- **Chips**: all
- **Cost before**: Building one encrypted 3-slot packet bit-by-bit took up to 1.7 ms on an ESP32-C6, pushing 3-slot pairs from every 3.75 ms to every 5 ms (sound trials 2 to 12).
- **What was done**: `br_air.c` replaces bit-by-bit CRC-16 and 7-bit whitening LFSR loops with byte-at-a-time lookup tables: `g_crc_step[256]` (512 B), `g_rev8[256]` (256 B), `g_whiten_bits8[128]` (128 B), and `g_whiten_next[128]` (128 B), populated once by `byte_tables_init()` (or placed in flash under `BR_CONST_TABLES=1`, entry 39).
- **Effect**: Reduced packet-build time on the link-layer path (exact isolated speedup not separately recorded; checked bit-for-bit against bit-serial code across thousands of packets in `test_fast_paths.c`).
- **Evidence**: **hardware measured** (active on all C6, C3, and S3 links) and **simulator only** (`test_fast_paths.c`); `components/softbr_a2dp/third_party/softbr/br_ll/br_air.c` `g_crc_step`, `g_rev8`, `g_whiten_bits8`, `g_whiten_next`.
- **Where**: `components/softbr_a2dp/third_party/softbr/br_ll/br_air.c` `byte_tables_init()`, `br_crc16_compute()`, `br_whiten_bits()`, `br_whiten_bytes()`
- **Status**: replaced on 2026-12-28 by entry 77, which works without these tables

### 10. Adaptive slot-build allowance and ready-keystream fast slot pick (fast_pick, M3)
- **Chips**: all
- **Cost before**: In central mode, a single slow encrypted build (when the precomputed keystream missed) pushed the packet to a later master slot; because the next keystream prediction used the last slot's distance, the link stayed stuck on the slower cadence. In peripheral mode, prebuilding all slot answers with E0 exceeded the fixed margin on C6, causing every window to arrive too late (no inquiry ID heard).
- **What was done**: `pair_built_in_time()` tracks build durations in three separate adaptive allowances `build_allow_us[3]` (raising immediately to `1.25x` measured build time, decaying 15/16 per pair). With `fast_pick` (M3, default on, requires `ks_ahead`), `build_class = 2` lets a pair with a ready keystream pick the earliest slot its shorter allowance permits (`fast_clk`). It takes `ks_clk` when 0 to 4 ticks ahead and predicts the next keystream from `fast_clk` rather than the fallback slot. On the peripheral side, `sl_built()` tracks answer-build time into `s->build_us` (fading by 1/16 per slot, capped at `SL_BUILD_MAX_US = 1100 us` in code; note conflict below) and adds it in `sl_lead()`. See hardware-hacks.md #24 and #73 "Peripheral lead allows for the time to build the answers".
- **Effect**: Peripheral `sl_built()` took C6 inquiry from 0 heard to 52 heard and 51 answered in 45 s (2026-12-16). Central `fast_pick` is verified in `host/sim_c3.c`; per `docs/status.md`, `fast_pick` has not yet been benchmarked on hardware in this version. The peripheral build-time cap `SL_BUILD_MAX_US` (`br_slave.c` `SL_BUILD_MAX_US`) was 600 us during the inquiry measurement and is 1100 us now.
- **Evidence**: **hardware measured** (`sl_built` on C6); **simulator only** (`fast_pick` in `sim_c3.c`); `UPSTREAM.txt`; `docs/status.md`.
- **Where**: `components/softbr_a2dp/third_party/softbr/br_ll/br_engine.c` `br_engine_init()`, `pick_next_master_clk()`, `pair_built_in_time()`, `br_i_schedule_next_step()`, `components/softbr_a2dp/third_party/softbr/br_ll/br_slave.c` `sl_lead()`, `sl_built()`
- **Status**: in use (`fast_pick` default on; `sl_built` always on)

### 11. Central quick-polling after peripheral data and idle POLL sleep
- **Chips**: all
- **Cost before**: Without quick polling after a peripheral payload, a peripheral streaming to an idle central received only one packet per keepalive POLL interval (19 kbit/s with 1-slot packets in `sim_duplex`). With an initial 10 ms hold, an audio peripheral emitting media packets every 17 to 41 ms still waited for the next POLL, causing its rate control to mistake the wait for a full link and drop to bitpool 10. Conversely, polling continuously on an idle link wastes radio air time needed by Wi-Fi or BLE.
- **What was done**: When the central receives a non-empty peer payload, it sets `peer_data_recent` and polls immediately (`has_work = true`) for `BR_PEER_DATA_HOLD_US = 50000 us` (50 ms, raised from 10 ms). When `!has_work` and the next keepalive POLL (`poll_interval_slots = 24`, 15 ms) is more than 3,500 us away, the engine arms its timer for `wait_us - 2000` us and schedules no radio items.
- **Effect**: Raising `BR_PEER_DATA_HOLD_US` from 10 ms to 50 ms helped C6-peripheral-to-C3-central streaming hold bitpool 28 (~200 kbit/s SBC, 0 dropped/lost over 5 minutes). Idle POLL sleep effect is not separately measured.
- **Evidence**: **hardware measured** (`BR_PEER_DATA_HOLD_US` 50 ms on C6-to-C3) and **simulator only** (`sim_duplex` 19 kbit/s baseline); `docs/peripheral-role.md` ("3-slot packets into the C3").
- **Where**: `components/softbr_a2dp/third_party/softbr/br_ll/br_engine_int.h` `BR_PEER_DATA_HOLD_US`, `components/softbr_a2dp/third_party/softbr/br_ll/br_engine.c` `br_i_schedule_next_step()`
- **Status**: in use

### 70. The radio path's code in RAM (BR_HOT_IN_IRAM)
- **Chips**: all (measured on the C3 and the C6)
- **Cost before**: Between an answer and the next packet about 5 KB of code runs once. On a chip that does other work in
  between (an e-paper reader that draws and reads its card while it plays) none of it is in the flash cache by then. Each
  line of 32 bytes costs 1 to 2 us, and the next slot was picked about 850 us after the answer's slot began, too late for
  most of the early ones.
- **What was done**: `BR_HOT` marks 18 functions on that way: reading a short answer (entry 74), the acknowledgement,
  picking the slot, putting the packet together, its CRC, whitening and cipher. With `BR_HOT_IN_IRAM=1` they are in RAM.
  Marking 20 KB, everything the profile showed, brought more (the last row), but few applications can spare that.
- **Effect**: a C3 with a C6 as the receiver, both encrypted, no packet lost in any of the runs:

  | In RAM | Slot picked after | Bitpool | Air time |
  |---|---|---|---|
  | nothing | about 850 us | 37 | 87 % |
  | 5.1 KB (`BR_HOT_IN_IRAM=1`) | about 700 us | 37 | 72 to 78 % |
  | 20 KB (trial) | about 600 us | 46 | 84 % |

  A C6 gains processor time: as a sink it needs 32.8 % with the option and 38.0 % without, as a source 22.6 and 28.6 %. The
  share of the controller's library fell too (4.5 to 3.6 % of a sink), probably because less code competes for the flash
  cache. The option takes 5.5 KB on a C6.

- **Evidence**: **hardware measured** (2026-12-26, the C6 2026-12-29); `tools/check_iram.py` checks where the functions end
  up.
- **Where**: `components/softbr_a2dp/third_party/softbr/br_ll/br_fast.h` (`BR_HOT`), `softbr_memory.h` (`BR_HOT_IN_IRAM`)
- **Status**: in use; on by default (on a C6 since 2026-12-29), off with the low memory setting

### 72. C3/S3 central: the next packet planned 290 us ahead instead of 872
- **Chips**: C3, S3 (measured on the C3)
- **Cost before**: The ROM's scheduler wants 872 us of notice on top of the 0.4 to 0.9 ms in which a packet is built, so
  the air stood still for a slot pair or two after every answer.
- **What was done**: A connection's packet goes straight into the ring that the scheduler feeds, when nothing else of ours
  is there (`docs/hardware-hacks.md` 121).
- **Effect**: bitpool 31 to 37 on the way from a C3 to a C6, with the code still in flash.
- **Evidence**: **hardware measured** (2026-12-26)
- **Where**: `components/softbr_a2dp/port/rwbt/br_c3_radio.c` (`c3_sched_tx_rx`)
- **Status**: in use

### 74. Short answers read without the general decoder
- **Chips**: all, as the central
- **Cost before**: Most answers of headphones to a stream are NULL packets of 126 us. They went through the decoder for
  every kind of packet, 3 KB of code with searches for lost bits and FHS seeds.
- **What was done**: `short_answer()` looks for a NULL or POLL with its bits in place: at most 3 errors in the part of the
  sync word it sees, the header by majority of three, a right HEC. Anything else goes to the general decoder as before.
- **Effect**: only this small one has to be in RAM (entry 70). The two agree on 20,000 damaged packets.
- **Evidence**: **simulator only** for the comparison (`test_air.c`, `test_short_answers`); in all runs of entry 70's
  second row from 2026-12-26 on.
- **Where**: `components/softbr_a2dp/third_party/softbr/br_ll/br_air.c` (`short_answer`, `br_air_extract_rx`)
- **Status**: the separate function is gone since 2026-12-28: the decoder of entry 77 is small enough to be in RAM as far as a short answer needs it, and calls the code for payloads and searches in flash

### 77. Checks, whitening and hopping by words
- **Chips**: all (measured on the C3 and the C6)
- **Cost before**: CRC, HEC and whitening went byte by byte through 1 KB of tables (entry 9), the central's decoder bit by
  bit. A C3 needed 290 us of computing to take a full DH3 packet apart. `br_crypto.c` had 512 bytes more for the pairing
  cipher.
- **What was done**: The packet coding was written anew (`br_bits.h`, `br_air.c`). The CRC takes 32 bits at a time: its
  quotient is a product of few factors, each of them some shifts. Whitening makes the next 32 bits from the 64 before
  them, since `x^57 + x^18 + 1` is a multiple of its polynomial. Header bits go through the 1/3 code six at a time,
  payloads through the 2/3 code ten at a time with 128 bytes of tables that the interrupt shares. The hop box works on
  whole words. The tables of the pairing cipher are constants in flash.
- **Effect** (cycles at 160 MHz, everything in the cache, and with the cache flushed before each call):

  | | C3 before | C3 now | C6 before | C6 now |
  |---|---|---|---|---|
  | Build a full DH3 | 12,522 / 15,215 | 3,547 / 4,763 | 11,559 / 35,871 | 3,209 / 19,495 |
  | Build a full DH3, encrypted | 40,558 / 58,419 | 32,337 / 48,041 | 38,926 / 80,123 | 31,122 / 65,097 |
  | Build a NULL | 4,033 / 6,375 | 650 / 1,805 | 3,778 / 23,155 | 610 / 10,971 |
  | Take a full DH3 apart (central) | 46,609 / 68,927 | 4,017 / 16,893 | 44,818 / 77,365 | 3,850 / 27,597 |
  | Take a NULL apart (central) | 1,071 / 2,651 | 862 / 1,701 | 1,024 / 9,403 | 820 / 12,403 |
  | Full DH3 in the interrupt | 8,247 / 8,860 | 3,384 / 4,000 | 7,322 / 8,192 | 3,222 / 4,087 |
  | Prepare a window | 3,060 / 7,727 | 1,260 / 5,249 | 2,770 / 7,443 | 1,149 / 5,193 |
  | Channel with a hop map | 817 / 4,383 | 440 / 3,189 | 711 / 8,271 | 388 / 5,775 |

  The E0 key stream takes as long as before, and is most of the work on an encrypted packet. Static RAM and instruction
  RAM together: 0.9 KB less on a C3 and 1.1 KB less on a C6 with the standard memory setting; with the low one 1.1 KB less
  on a C3 and 0.5 KB more on a C6, whose tables were in flash. The program is 1.8 to 2.7 KB smaller.
- **Evidence**: **hardware measured** (2026-12-28) for the times. The results were compared with those of the earlier code
  for millions of packets, slots and keys, and with the sample data of the specification (`test_bits.c`, `test_air.c`,
  `test_hop.c`, `test_crypto.c`). The fuzz test `fuzz_air.c` compares the interrupt's decoder with the other one.
- **Where**: `components/softbr_a2dp/third_party/softbr/br_ll/br_bits.h`, `br_air.c`, `br_fast.c`, `br_hop.c`, `br_crypto.c`
- **Status**: in use

---

## Receive throughput

### 12. Derived BD_ADDR with two length bytes in the LAP for 3-slot reception
- **Chips**: all (used by C6 peripheral and C3/S3 central)
- **Cost before**: Correlating sync-word bits 0..31 made the BLE modem read `LAP[13:6] = 46` as the packet length byte (1-slot only). Streaming audio into a C6 peripheral or C3 central was limited to ~57 kbit/s (265 exchanges/s x 27 B DH1), below the ~80 kbit/s needed even at bitpool 10, dropping 1,741 of 3,714 media packets in a 150 s C3-to-C6 run.
- **What was done**: `br_derive_c6_bdaddr()` sets both `LAP[13:6] = 46` (offset 0, 1-slot packets) and `LAP[21:14] = 196..203` (`BR_LONG_LEN_MIN..BR_LONG_LEN_MAX`, offset 8, full 196-byte DH3/DM3 packets ending at P + 1657..1713 us, in time for C6's P + 1774 us answer). Both 32-bit windows must satisfy `br_access_addr_quality_ok()`; 1,295 of 2,048 choices of the remaining 11 hashed LAP bits pass. Long windows correlate sync bits 8..39 and restore framing with zero bit shifts (`br_long_window_frame()`). Because both directions of a link use the central's access code, a C3/S3 central with a derived LAP receives 3-slot packets from any peripheral. See hardware-hacks.md #12, #74, and #79.
- **Effect**: C3-to-C6 throughput jumped from ~57 kbit/s (half of media packets dropped) to 223 kbit/s SBC / 231 kbit/s L2CAP at bitpool 34 (10-minute run: 106,940 3-slot packets heard and answered out of 107,114, 0 media packets dropped, 0 lost). C6-to-C3 reached ~200 kbit/s SBC at bitpool 28 (5-minute run: 59,258 3-slot packets, 0 dropped, 0 lost).
- **Evidence**: **hardware measured**; `docs/peripheral-role.md` ("First audio into a C6 sink", "3-slot packets into the C6", "3-slot packets into the C3").
- **Where**: `components/softbr_a2dp/third_party/softbr/br_ll/br_hop.h` `br_derive_c6_bdaddr()`, `BR_LONG_LEN_MIN`, `BR_LONG_LEN_MAX`, `br_lap_takes_3slot()`, `br_long_window_frame`, `components/softbr_a2dp/third_party/softbr/br_ll/br_hop.c` `br_lap_takes_3slot()`, `br_derive_c6_bdaddr()`, `components/softbr_a2dp/port/esp32c6/port.cmake`, `components/softbr_a2dp/port/rwbt/port.cmake`
- **Status**: in use

### 13. Per-central access-address offset selection and byte-wise reframing
- **Chips**: C6 (peripheral), C3/S3 (central); engine helper for all
- **Cost before**: Relying on offset 8 limited 3-slot peripheral reception to boards carrying the derived LAP (only 6.1% of arbitrary LAPs have a suitable length byte at offset 8), leaving foreign centrals stuck at 1-slot packets (57 kbit/s). In the C3 probe, bit-by-bit reframing (`reframe_bits`) added about 1 us per byte (~200 us per DH3) to the RX interrupt.
- **What was done**: At link setup, `br_pick_offsets()` scans all 21 offsets `k = 0..20` (`BR_OFFSET_MAX`) of the central's sync word, including the 4-bit trailer for `k > 16` via `br_offset_len()`. It prefers offset 8 (3-slot) and offset 0 (1-slot) so our own addresses stay unchanged, then rule-passing offsets in range (`196..203` or `40..50`), then the shortest longer offset (handled by the C6 receive cut or early look, entry 4), and falls back to non-rule-passing offsets only if needed. `offsets_of()` caches the result per sync word. `br_frame_from_offset()` realigns received bytes byte-wise (two shifts per byte) instead of bit-by-bit. Both `BTC_PERIPHERAL_RX_BY_LAP` and `BTC_CENTRAL_RX_BY_LAP` allow 3-slot packets in LMP whenever `of.has_long` is true. See hardware-hacks.md #82 "Peripheral: the access address at an offset chosen for each central, and the cut".
- **Effect**: Exhaustive sweep over all 2^24 LAPs (`host/lap_share.c`): 95.44% of centrals obtain 3-slot reception (45.66% via the cut) and 100% obtain a full-DH1 1-slot offset (61.03% via early look). On hardware with a synthetic foreign LAP (`-DSOFTBR_TEST_LAP`, chosen offset 4, length 210): 300 s C3-to-C6 streamed at bitpool 34 with 51,644/51,644 3-slot packets answered (1 late, 0 dropped/lost), and 300 s C6-to-C3 streamed at bitpool 28 with 59,213 packets (0 dropped/lost).
- **Evidence**: **hardware measured** and **simulator only** (`lap_share`, `test_air`, `sim_duplex --foreign`); `docs/re/c3-slave-timing.md` section 10; `docs/re/c6-slave-timing.md` ("Offsets of the access address and the cut"); `docs/peripheral-role.md` ("3-slot packets from any central").
- **Where**: `components/softbr_a2dp/third_party/softbr/br_ll/br_hop.h` `BR_OFFSET_MAX`, `BR_SHORT_LEN_MIN`, `BR_SHORT_LEN_MAX`, `br_offsets_t`, `br_pick_offsets()`, `br_offset_len()`, `br_frame_from_offset()`, `components/softbr_a2dp/third_party/softbr/br_ll/br_hop.c` `pick_one()`, `pick_shortest()`, `br_pick_offsets()`, `br_frame_from_offset()`, `components/softbr_a2dp/third_party/softbr/c6/main/br_c6_radio.c` `offsets_of()`, `br_c6_schedule_rx_reply()`, `components/softbr_a2dp/port/rwbt/br_c3_radio.c` `drain_rx_descs_isr()`, `setup_rx_slot_locked()`, `components/softbr_a2dp/third_party/softbr/p4_bt_classic/src/btc_host.cpp` `evt_worker_task()`, `connect_internal()`
- **Status**: in use

### 14. On-demand 3-slot central RX windows (BR_RX_LONG_HOLD_US)
- **Chips**: C3, S3 (engine logic for all)
- **Cost before**: A central window configured for 3-slot answers holds the C3 receiver open to the end of a 3-slot length byte even when the peripheral replies with a 1-slot packet or NULL, costing a slot pair (~1.2 ms per POLL on an idle link).
- **What was done**: `br_engine.c` requests `max_len = BR_RX_LEN_3SLOT` (and passes `sync_word` for shifted correlation) only while `rx_slots_allowed >= 3` and the peripheral sent a multi-slot packet within the last `BR_RX_LONG_HOLD_US` (100 ms); otherwise it reverts to 1-slot windows. See hardware-hacks.md #79.
- **Effect**: Avoids the 1.2 ms-per-POLL penalty on idle links and 1-slot-only peripherals while maintaining full 3-slot throughput during streaming (C6-to-C3 5-minute run: 59,258 3-slot packets, 0 dropped/lost).
- **Sooner back to short ones (2026-12-25)**: 100 ms of long windows after a single long packet were too much for a
  central that plays music. A headset asks for the new track's title in one packet of 3 slots; the windows after it took
  the time of the music, 18 packets waited, and the 150 ms that a sink buffers ran out at every change of the track. A
  central with packets of its own waiting now goes back to short windows after one short answer
  (`BR_RX_LONG_CAME`), or after eight if the long packet's CRC was wrong and it is still owed (`BR_RX_LONG_OWED`). One
  that has nothing to send keeps the 100 ms, so music from the peripheral is as fast as before. Simulator, a C6 with music
  at 92 % and questions of 40 bytes: 17 % of the music's packets more than 100 ms late before, 1 % after.
- **Evidence**: **hardware measured** (C6-to-C3) and **simulator only** (`sim_duplex --c3`); `docs/peripheral-role.md` ("3-slot packets into the C3").
- **Where**: `components/softbr_a2dp/third_party/softbr/br_ll/br_engine_int.h` `BR_RX_LONG_HOLD_US`, `components/softbr_a2dp/third_party/softbr/br_ll/br_engine.c` `br_i_schedule_next_step()`
- **Status**: in use

### 15. Adaptive Frequency Hopping channel avoidance (btc_afh.h)
- **Chips**: all
- **Cost before**: A nearby Wi-Fi network overlapping ~20 contiguous Bluetooth channels reduces answer rates on those channels to 0..40% (vs 70..90% on clear channels), wasting air time on retransmissions.
- **What was done**: Every 10 s while streaming, the host reads per-channel pair/answer counts via `BR_VS_GET_CHAN_WINDOW` (counts halve together at 255 to preserve ratios). `btc_afh_window()` finds the 90th-percentile reference channel (requiring >= 20 judged channels with >= 6 pairs each and reference >= `BTC_AFH_MIN_REF_PCT = 65%`) and marks channels below half the reference as low. It removes a channel that is low alongside a low or already-excluded neighbour in two consecutive windows, or in one window on repeat failure. It keeps at least `BTC_AFH_MIN_USED = 20` channels and retries removed channels after `BTC_AFH_OUT_WINDOWS = 6` windows (1 minute), doubling hold-out time up to 8 minutes (`BTC_AFH_MAX_STRIKES = 3`). `BR_VS_SET_AFH` sets the AFH instant 320 slots ahead (was 160).
- **Effect**: In host tests (`components/softbr_a2dp/test/afh_test.c`), drops a simulated Wi-Fi band (20% answer rate vs 85% clear) while causing at most 4 spurious map changes in 1,000 windows on uniform 30..90% links. Not yet run on hardware in this version (`components/softbr_a2dp/docs/integration.md`).
- **Evidence**: **simulator only** (`components/softbr_a2dp/test/afh_test.c`); `UPSTREAM.txt`; `components/softbr_a2dp/docs/integration.md`.
- **Where**: `components/softbr_a2dp/third_party/softbr/p4_bt_classic/src/btc_afh.h` `btc_afh_t`, `btc_afh_window()`, `BTC_AFH_MIN_REF_PCT`, `BTC_AFH_MIN_USED`, `BTC_AFH_OUT_WINDOWS`, `BTC_AFH_MAX_STRIKES`, `components/softbr_a2dp/third_party/softbr/br_ll/br_engine.c` `handle_vendor_brc6()`, `components/softbr_a2dp/third_party/softbr/br_ll/br_proto.h` `BR_VS_GET_CHAN_WINDOW`
- **Status**: in use (built and host-tested; not yet run on hardware in this version)

---

## Crypto

### 16. Byte-at-a-time 32-bit E0 stream cipher with two-step combiner table
- **Chips**: all
- **Cost before**: The initial bit-serial E0 implementation kept the ESP32-C6 link-layer task so busy on an encrypted link that it stopped serving its host. A second byte-at-a-time version using 64-bit variables and 56 serial startup ticks still took 310 us to initialise and 2 us per byte on C6 (368 us for a 30-byte packet, 640 us for a 3-slot packet).
- **What was done**: `br_crypto.c` splits the 33-bit and 39-bit LFSRs into 32-bit `lo`/`hi` halves for 32-bit RISC-V/Xtensa registers, and replaces ticks 0..24 (before any feedback switch closes) with direct parallel load `e0_first_25()` so only 15 serial ticks (t = 25..39) run bit-by-bit. It steps LFSR1/2 by 8 bits and LFSR3/4 by two 4-bit nibbles per byte, and folds two steps of the summation combiner into a 4,096-byte lookup table `g_e0_fsm2[4096]` (alongside 256-byte `g_e0_fsm[256]`).
- **Effect**: Removed the 64-bit register overhead and 25 serial startup ticks; verified against Core Spec Vol 2 Part G sample data (`test_crypto.c`), 400 random keys against the prior version (`test_fast_paths.c`), and 5,000 random cases (467,522 bytes) against independent Python reference `host/e0_ref.py`. Exact isolated timing before `e0_run` (entry 17) is not separately recorded beyond the 2 us/byte figure.
- **Evidence**: **hardware measured** (active on all encrypted links on C6, C3, S3) and **simulator only** (`test_crypto.c`, `test_fast_paths.c`, `host/e0_ref.py`); `components/softbr_a2dp/third_party/softbr/br_ll/br_crypto.c` `g_e0_fsm`, `g_e0_fsm2`, `e0_init_fsm()`, `e0_first_25()`, `e0_byte()`.
- **Where**: `components/softbr_a2dp/third_party/softbr/br_ll/br_crypto.c` `g_e0_fsm`, `g_e0_fsm2`, `e0_init_fsm()`, `e0_taps_now()`, `e0_spread()`, `e0_rev8()`, `e0_byte()`, `e0_first_25()`, `br_crypto_e0_keystream()`
- **Status**: the 32-bit registers are in use; `g_e0_fsm` and `g_e0_fsm2` are gone since 2026-12-26 (entry 75)

### 17. IRAM local-variable E0 keystream loop with bit-spread table (e0_run)
- **Chips**: all (measured on C6)
- **Cost before**: Generating 192 bytes of E0 keystream before every 3-slot peripheral window took 445 us (~2 us/byte) on an ESP32-C6; combined with building a reply packet, it missed the next central slot.
- **What was done**: Added `e0_run()` in `IRAM_ATTR` (`BR_ISR_CODE`), keeping all six LFSR state words and `blend` in local register variables, unrolling the four `g_e0_fsm2` lookups per byte, and replacing the `e0_spread()` bit-interleaving shifts with a 256-entry 32-bit lookup table `g_e0_spread[256]` (1 KB, populated lazily on first call). Used for both the mixing phase and keystream output. See hardware-hacks.md #78 "E0 key stream at 1.2 us a byte on the ESP32-C6".
- **Effect**: Cut 192-byte E0 keystream generation on C6 from 445 us to 237 us (~1.2 us/byte, nearly 2x faster).
- **Evidence**: **hardware measured** (C6, 2026-12-16); `docs/hardware-hacks.md` #78; `docs/peripheral-role.md` ("3-slot packets into the C6").
- **Where**: `components/softbr_a2dp/third_party/softbr/br_ll/br_crypto.c` `e0_run()`, `g_e0_spread`, `br_crypto_e0_keystream()`
- **Status**: in use, with the tables of entry 75 since 2026-12-26

### 18. TX and RX E0 keystream precomputation while a pair is on air (ks_ahead, M1)
- **Chips**: all (hardware measured on C3)
- **Cost before**: On an ESP32-C3, E0 keystream generation accounted for about 440 us of a ~650 us DH3 build (~2/3 of total build time), sitting directly inside the turnaround gap between an RX report and the next TX slot. In C3 latency tests, streaming fell below 240 kbit/s once controller latency reached +300 us.
- **What was done**: While a pair is in flight (`pair_in_flight`) after `queue_pair()`, `br_engine.c` precomputes (1) the incoming answer's E0 keystream (`ks_rx_buf`, 32 B for 1-slot or `BR_KS_BYTES = 192 B` for 3-slot) first, because RX decode needs it first. It then precomputes (2) the next master TX packet's E0 keystream (`ks_buf`, 192 B) for the predicted slot `rx_clk + ks_delta`. When the answer arrives and the next packet is built, E0 reduces to a byte-wise XOR (`br_i_e0_cipher()`). Controlled by knob `ks_ahead` (default on).
- **Effect**: On an ESP32-C3 board (2026-12-04), TX `ks_ahead` kept streaming at 274 kbit/s even with +600 us added controller latency (vs dropping below 240 kbit/s at +300 us without it). Adding RX keystream precomputation contributed to reaching 8-slot (5 ms) exchanges on a C3 central receiving 3-slot packets (5 minutes clean, 0 dropped, 0 lost).
- **Evidence**: **hardware measured** (C3: TX latency test in an earlier version of the code; RX keystream on the current one) and **simulator only** (`sim_c3.c`); `docs/peripheral-role.md` ("3-slot packets into the C3"); `UPSTREAM.txt`.
- **Where**: `components/softbr_a2dp/third_party/softbr/br_ll/br_engine_int.h` `BR_KS_BYTES`, `br_engine`, `components/softbr_a2dp/third_party/softbr/br_ll/br_engine.c` `br_i_e0_cipher()`, `br_engine_init()`, `br_i_schedule_next_step()`, `handle_connected_rx()`
- **Status**: in use; since 2026-12-29 only for packets that are likely to need one (entry 78)

### 73. The key stream made ahead is for a packet that did not have to wait
- **Chips**: all, as the central
- **Cost before**: The key stream of the next packet is made for the slot that the last distance between two packets
  suggests (entry 18). After a pause, when the queue had been empty, that distance was the length of the pause. The next
  key stream was then for a slot two or three too late, and the packet waited for it or was ciphered anew.
- **What was done**: The distance is only learned from a packet that was ready when its turn came (`ks_waited`).
- **Effect**: key streams that fitted, on a C3 playing music with entries 70 and 72 in place: 24 and 41 % of the packets in
  two runs before; after it 58 and 66 % to a C6 and 79 % to a C3.
- **Evidence**: **hardware measured** (2026-12-26, "keystream ahead" in the diagnostics)
- **Where**: `components/softbr_a2dp/third_party/softbr/br_ll/br_engine.c` (`schedule_step`)
- **Status**: in use

### 75. E0 with 1.6 KB of tables, always in RAM
- **Chips**: all (measured on the C3)
- **Cost before**: The key stream loop (entry 17) looked up two steps of the combiner at a time in a table of 4 KB. With
  the tables in flash (entry 39) that is one random read after another: on a C3 that played, drew and read its card at the
  same time nearly every one missed the cache, and the key stream took 10 % of the processor.
- **What was done**: The combiner only asks how many of the four registers' output bits are set, 0 to 4. `g_e0_spread`
  (1,024 bytes) moves bit k of a byte to bit 3k, so adding four of its entries gives eight such numbers in one word.
  `g_e0_pair` (592 bytes) takes two of them at once. Both are small enough to stay in RAM with either memory setting.
  The start no longer goes bit by bit: ticks 24 to 55, in which the registers' feedback switches close one after another,
  run eight at a time as well (`e0_shift_in`).
- **Effect**: 5.4 % of the processor instead of 10.4 % in the same playback. 3.7 KB less RAM with the standard memory
  setting, 0.6 KB more with the low one, which had the large table in flash.
- **Evidence**: **hardware measured** (2026-12-26), the test vectors of the specification and 400 keys against the second
  version (`test_crypto.c`, `test_fast_paths.c`).
- **Where**: `components/softbr_a2dp/third_party/softbr/br_ll/br_crypto.c` (`e0_run`, `e0_shift_in`, `e0_init_tables`)
- **Status**: in use, instead of the tables of entries 16 and 17

### 78. Key streams only for packets that come
- **Chips**: all (measured on the C3 and the C6)
- **Cost before**: An E0 key stream belongs to a slot, and the engine made one for every slot in which a packet could come
  or go: 192 bytes for each window, and as many for each answer that might be sent. A C6 as a sink opens 593 windows a
  second and hears a packet in 212 of them. It used one key stream in eight and spent 28 % of its processor on them.
- **What was done**: A window gets no key stream. The first look at a packet that is coming in reads its header; if the
  packet has a payload, the radio's task makes the key stream while the rest arrives, 1.5 ms for a 3-slot packet. If the
  task does not get to it in time, the interrupt makes it at the end of the packet (`br_engine_rx_wants`, `sl_mask_more`).
  A C6 still answers in time then: with every key stream made that way it lost none of 3,203 music packets. On a C3 the
  answer is late and the packet comes again, but its task was in time for all of about 4,900 in each of three runs. The
  header of a 1-slot packet leaves too little time for that, so the 32 windows after one with a payload get the first
  32 bytes beforehand. Key streams for answers are made ahead only while there is something to send. A central makes the
  one for the next answer ahead only if answers have had a payload lately.
- **Effect**: the share of the processor that goes into encryption, and the whole load with entries 70, 79 and 80 as well:

  | | Encryption before | now | Whole load before | now |
  |---|---|---|---|---|
  | C6 sink, C3 source | 27.7 % | 4.4 % | 58.3 % | 33.2 % |
  | C3 sink, C6 source | 13.9 % | 4.3 % | 57.7 % | 45.8 % |
  | C3 source, C6 sink | 6.4 % | 3.6 % | 35.1 % | 30.2 % |
  | C6 source, C3 sink | 5.9 % | 3.9 % | 29.8 % | 22.6 % |
  | C6 hands-free unit in a call | 13.7 % | 5.5 % | 68.1 % | 56.6 % |
  | C3 gateway in a call | 4.5 % | 3.0 % | 49.6 % | 46.1 % |

  This is with the standard memory setting. Music from the C6 to the C3 runs at bitpool 46 now and ran at 37 before (entry
  80), the other way at 46 both times. With Secure Connections the cipher (AES-CCM) had no such waste: the whole load of a
  C6 sink went from 39.3 to 37.4 %, that of a C3 source from 34.2 to 33.4 %.
- **Evidence**: **hardware measured** (2026-12-29, `tools/profile.py`), **simulator** (`sim_duplex`), `test_fast_paths.c`
- **Where**: `components/softbr_a2dp/third_party/softbr/br_ll/br_slave.c` (`sl_mask_wants`, `sl_mask_more`), `br_engine.c`
  (`more_to_send`), `br_fast.c` (`br_fast_rx_extend`), `softbr_memory.h` (`BR_E0_START_IN_IRAM`)
- **Status**: in use. With every key stream made there, the interrupts used up to 964 of their 1,536 bytes of stack on a C3
  and 684 on a C6. With the low memory setting the interrupt cannot start a key stream (`BR_E0_START_IN_IRAM=0`, 1.3 KB
  less RAM). The rare packet that would need it comes again.

### 19. Single E0 keystream shared across both prebuilt peripheral replies
- **Chips**: all (hardware measured on C6)
- **Cost before**: `sl_link_arm()` prebuilds both the in-flight packet (`data`) and the queued next packet (`next`) for the same reply slot `rclk`. Running E0 independently for each pushed C6 build time to 634 us, causing the C6 peripheral to miss 4 in 10 central packets.
- **What was done**: `sl_link_arm()` computes one E0 keystream of `max(n1, n2)` bytes for `rclk` into the existing stack buffer `ks` (reused after `br_fast_rx_prepare()` finishes) and passes that buffer via `e0_cb_ctx_t` to both `br_air_build_packet_tx()` calls. See hardware-hacks.md #78.
- **Effect**: C6 slot build time fell from 634 us to 419..451 us. Note source conflict on the resulting packet reception share before entry 5's fix: the first measurement reported 9 in 10 central packets heard instead of 6 in 10, whereas `docs/hardware-hacks.md` #78 reports 8 in 10 instead of 6 in 10 (and 100% once entry 5's unused-item retirement fix landed).
- **Evidence**: **hardware measured** (C6, 2026-12-18); `docs/hardware-hacks.md` #78; `docs/peripheral-role.md` ("3-slot packets into the C3").
- **Where**: `components/softbr_a2dp/third_party/softbr/br_ll/br_slave.c` `sl_link_arm()`
- **Status**: in use

---

## Audio coding

### 20. Fixed-point integer SBC encoder (SBC_ENC_FIXED) and optional IRAM placement
- **Chips**: all (especially FPU-less C3 and C6)
- **Cost before**: The upstream encoder worked in floating point, which the C3 and C6 have to emulate. The first integer
  version (0.2.0) still took 128,801 cycles for a stereo frame of bitpool 28 on a C3, 28 % of the processor at 44.1 kHz.
- **What was done**: `SBC_ENC_FIXED=1` (always on): the analysis works on 16-bit history that moves once per frame instead of
  once per block, with a window table in Q33 and one `mulh` per tap, then a folded 8-point DCT with 12 multiplications in
  place of 8 x 16. Scale factors come from the OR of the magnitudes, the bit allocation from a histogram over the bits
  needed instead of repeated passes over all subbands, and the quantiser is one 32 x 32 multiplication per sample. Bits are
  written in bytes, the CRC goes four bits at a time. `SBC_ENC_IN_IRAM=1` puts the hot functions (`SBC_HOT`) into RAM.
- **Effect**: cycles for one stereo frame of 16 blocks, code in flash, 160 MHz:

  | Chip | Bitpool | 0.2.0 | now |
  |---|---|---|---|
  | C3 | 28, stereo | 128,801 | 47,382 |
  | C3 | 28, joint stereo | 134,637 | 50,159 |
  | C3 | 28, mono | 73,647 | 31,407 |
  | C6 | 28, stereo | 97,388 | 36,877 |
  | C6 | 28, joint stereo | 102,203 | 39,788 |
  | C6 | 28, mono | 58,128 | 25,677 |

  At 44.1 kHz stereo that is 10 % of a C3 instead of 28 %. The frames are the same bytes as before in all 15 settings
  compared on the chips. The encoder's state takes 824 bytes instead of 1,176 and the image 672 bytes less zeroed RAM, for
  368 bytes of tables in RAM and 1.8 KB more flash.
- **Evidence**: **hardware measured** (cycle counter, C3 and C6); `test_sbc_enc.c` compares the filterbank with one in
  double precision (at most 6 steps of 2^-13 off), the bit allocation with the specification's on 212,032 sets, and the
  noise of decoded frames with fixed floors.
- **Where**: `components/softbr_a2dp/third_party/softbr/p4_bt_classic/src/sbc_enc.c`, `components/softbr_a2dp/test/test_sbc_enc.c`,
  `components/softbr_a2dp/CMakeLists.txt`
- **Status**: in use (`SBC_ENC_FIXED=1`); `SBC_ENC_IN_IRAM=1` off by default and not measured

### 21. Mono-on-stereo single-channel analysis filterbank shortcut
- **Chips**: all
- **Cost before**: Encoding stereo PCM whose left and right channels are identical (for example mono audio or the 440 Hz test tone on a stereo A2DP stream) ran the 80-tap polyphase analysis filterbank and 8x16 cosine matrixing twice per block.
- **What was done**: `sbc_encode_frame()` checks whether `pcm[2*i] == pcm[2*i + 1]` across the frame. If so, it sets `n_analysed = 1`, analyses only channel 0, copies `sb_sample[blk][0]` to `sb_sample[blk][1]`, and records `enc->x1_from_x0 = true` so channel 1's filter history `enc->x[1]` is synced from `enc->x[0]` only when channels next differ.
- **Effect**: Halves analysis filterbank computation on identical-channel stereo frames; isolated CPU time savings not measured.
- **Evidence**: **hardware measured** (active during `a2dp_tone` streaming) and **simulator only** (`test_sbc_transcode.c`, `test_sbc_dec.c`).
- **Where**: `components/softbr_a2dp/third_party/softbr/p4_bt_classic/src/sbc_enc.c` `sbc_encode_frame()`
- **Status**: in use

### 22. DH3-aligned SBC frame packing and adaptive top-of-step bitpool control
- **Chips**: all
- **Cost before**: Packing arbitrary SBC frame sizes into L2CAP media packets left 3-slot packets (`BR_DEFAULT_DH3_CAP`, then 168 B to keep > 180 us PLL turnaround margin; 183 since entry 71) partially empty, wasting air time. A fixed bitpool either dropped packets when headsets scanned away (~30% of the time in sound trials 11 and 12) or underused clean links.
- **What was done**: `btc_rate_packing()` searches 1..3 DH3 packets (`BTC_RATE_MAX_DH3`) and 1..15 SBC frames (`BTC_RATE_MAX_FRAMES`) within `mtu` and `dh3_cap` (accounting for 17 B of L2CAP + RTP + SBC payload headers) to maximise frames per DH3 (`k / m`). Because several consecutive bitpools require the exact same DH3 count per frame, `btc_rate_top_of_step()` always picks the highest bitpool on that step ("it is free"). `btc_rate_end_window()` measures the controller busy fraction `busy_pct`. It steps up after 3 windows (`BTC_RATE_UP_WINDOWS`) when projected next-step load stays under `BTC_RATE_UP_PCT = 85%`, and steps down immediately on any packet loss or `busy_pct > 95%` (`BTC_RATE_DOWN_PCT`), holding for 10 windows (`BTC_RATE_HOLD_WINDOWS`). After 0.2.0 it also answers between windows: one step every 2 s was too slow for a stream that starts well above what the link carries (0.2.0, an ESP32-C6 to headphones: 162 packets lost in the first 15 s). `btc_rate_sent()` measures what the link carries over 0.4 to 2 s. When more than 200 ms of sound wait (`btc_rate_queue()`, `BTC_RATE_CROWD_US`; one absence of the headphones explains 60 to 120 ms), the bitpool goes at once to 90 % of that rate (`BTC_RATE_CARRY_PCT`) and stays there until the queue is empty again. The bitpool a stream starts with is a guess too, so the first way up is not one step but as many as three good windows leave room for (`glimpse`): a careful start on a C3 went from 17 to 28 in 30 s, now in 11 to 14.
- **After a bad moment**: a queue that fills up once, in the middle of a stream, says little about the link: five bad seconds
  took a C3's stream from bitpool 42 to 13, held it there for 20 s and then let it up a step every 6 s. Now the way up is as
  far as three good windows leave room for, as after a start; when the queue fills up again within a minute, the old careful way.
  In the simulated link (gone once for 0.3 to 1.5 s, 23 speeds): bitpool 32 on average 40 s later instead of 13 to 23, with as
  many gaps and losses; where it keeps happening, at most about one gap more in five minutes.
- **Effect**: Hardware measured across all chips: C3-to-C6 holds bitpool 34 (6 x 81 B frames = 503 B in 3 DH3, 223 kbit/s SBC / 231 kbit/s L2CAP, 0 dropped in 10 min); C6-to-C3 holds bitpool 28 (~200 kbit/s SBC, 0 dropped in 5 min); a pair of commercial headphones adapts cleanly (bitpool 17..34 on C6, 20..35 on C3, 23 on S3).
- **Evidence**: **hardware measured**; `docs/status.md`; `docs/peripheral-role.md` ("3-slot packets into the C6", "3-slot packets into the C3").
- **Where**: `components/softbr_a2dp/third_party/softbr/p4_bt_classic/src/btc_rate.h` `btc_rate_packing()`, `btc_rate_top_of_step()`, `btc_rate_end_window()`, `BTC_RATE_UP_PCT`, `BTC_RATE_DOWN_PCT`, `BTC_RATE_HOLD_WINDOWS`, `BTC_RATE_MAX_DH3`, `BTC_RATE_MAX_FRAMES`, `btc_rate_sent()`, `btc_rate_queue()`, `components/softbr_a2dp/third_party/softbr/p4_bt_classic/src/btc_host.cpp` `stream_worker_task()`, `components/softbr_a2dp/third_party/softbr/br_ll/br_proto.h` `BR_DEFAULT_DH3_CAP`
- **Status**: in use

### 71. 3-slot packets filled to the last byte (183 instead of 168)
- **Chips**: all, as a source
- **Cost before**: 3-slot packets were kept to 168 bytes, a margin for the radio's change from sending to receiving that
  was chosen before anything had been measured. Every packet left 8 % of its slots unused.
- **What was done**: `BR_DEFAULT_DH3_CAP` is 183, all that a DH3 holds. A media packet may then have 532 bytes
  (`BTC_MEDIA_PKT_MAX`, 512 before): with the old limit the queue refused the longest ones, and the music broke off.
- **Effect**: from a C3 to a C6 bitpool 28 became 31 at the same air time. The steps are now 17, 20, 23, 26, 28, 31, 37 and
  46.
- **Evidence**: **hardware measured** (2026-12-26), C3 source to C6 and C3 sinks; **simulator** (`sim_duplex`)
- **Where**: `components/softbr_a2dp/third_party/softbr/br_ll/br_proto.h`,
  `components/softbr_a2dp/third_party/softbr/p4_bt_classic/src/btc_media_queue.h`
- **Status**: in use

### 76. The last step of the bitrate: a limit of 88 % instead of 85
- **Chips**: all, as a source (measured on the C3)
- **Cost before**: The control goes up a step when the load it expects from it stays below 85 % of the air time
  (`BTC_RATE_UP_PCT`). From bitpool 37 at 71 to 73 % the next step (46) comes to 86 to 88 %, so a good link stayed at 37.
- **What was done**: `BTC_RATE_UP_PCT` can be set from the build. A player with a large reserve of coded sound (entry 68,
  400 ms) sets it to 88; the way down (95 %, or a packet lost) is unchanged.
- **Effect**: bitpool 46 (290 kbit/s) instead of 37 (240) from a C3 to a C6, at 83 to 87 % of the air time, for a whole song
  of 227 s without a packet lost. The recording is 24.6 dB above its difference from the original, 21.4 dB before.
- **Evidence**: **hardware measured** (2026-12-26)
- **Where**: `components/softbr_a2dp/third_party/softbr/p4_bt_classic/src/btc_rate.h`
- **Status**: off by default (85)

### 23. Host-side A2DP source media queue for peer absences
- **Chips**: all
- **Cost before**: Commercial speakers stop answering for 60 to 120 ms several times per second while scanning for other devices (sound trial 11, 2026-11-11: runs of 9 to 20 unanswered pairs every second). The controller's 8-packet flight budget held only ~70 ms of audio, causing the host to discard 1.3 media packets per second even when average link capacity sufficed.
- **What was done**: Added a lock-free single-task ring buffer `btc_media_queue_t` (`BTC_MEDIA_QUEUE_DEPTH = 32` packets, ~279 ms at 3 frames/packet and 44.1 kHz, or more at higher frame counts) in the stream task so packets wait until the link catches up (at nearly twice stream rate). When the queue is full it drops the oldest packet, which bounds the latency.
- **Effect**: Eliminated routine media drops during peer scan absences (hardware measured: 0 drops after initial startup from the C6 to headphones over 76,000+ packets and from the C3 after the first 10 s; 0 drops over 10 min C3->C6 and 5 min C6->C3).
- **Evidence**: **hardware measured**; `components/softbr_a2dp/third_party/softbr/p4_bt_classic/src/btc_media_queue.h` `btc_media_queue_t`; `components/softbr_a2dp/docs/options.md`.
- **Where**: `components/softbr_a2dp/third_party/softbr/p4_bt_classic/src/btc_media_queue.h` `BTC_MEDIA_QUEUE_DEPTH`, `BTC_MEDIA_PKT_MAX`, `btc_media_queue_push()`, `btc_media_queue_front()`, `btc_media_queue_pop()`, `components/softbr_a2dp/third_party/softbr/p4_bt_classic/src/btc_host.cpp` `BtcRuntime`, `stream_worker_task()`
- **Status**: in use

### 24. Subband-domain stored-SBC transcoding (sbc_transcode_frame)
- **Chips**: all
- **Cost before**: Playing pre-encoded bitpool-53 `.sbc` files over a link running at a lower adaptive bitpool (or with software volume attenuation) via full decode-to-PCM and re-encode would run both the synthesis and analysis filterbanks on every frame.
- **What was done**: `sbc_transcode_frame()` unpacks bits byte-at-a-time (`bit_in_get()`, faster than the reference decoder's bit-by-bit reader) and dequantises directly into Q13 subband samples using one precomputed 32-bit reciprocal per subband (`recip[ch][sb]`, replacing per-sample division). It then applies linear volume scaling (`gain_q15`) in the subband domain and re-encodes with `encode_subbands()` at the link's current bitpool. Stored frames share the existing `pcm_ring` and the 128-stereo-sample PCM scratch buffer (`kSbcStoredMax = 512 B`).
- **Effect**: Host-tested (`components/softbr_a2dp/test/test_sbc_transcode.c`), not yet run on hardware in this version (`docs/status.md`); CPU time savings not measured.
- **Evidence**: **simulator only** (`components/softbr_a2dp/test/test_sbc_transcode.c`); `UPSTREAM.txt`; `docs/status.md`.
- **Where**: `components/softbr_a2dp/third_party/softbr/p4_bt_classic/src/sbc_enc.c` `bit_in_get()`, `sbc_transcode_frame()`, `components/softbr_a2dp/third_party/softbr/p4_bt_classic/src/btc_host.cpp` `kSbcStoredMax`, `stream_worker_task()`
- **Status**: in use (when `softbr_a2dp_write_sbc` is called; not yet run on hardware)

### 25. 32 kHz streaming option with symmetric Q15 anti-aliasing low-pass
- **Chips**: all
- **Cost before**: Streaming at 44.1 or 48 kHz spends limited Soft-BR air capacity on frequencies above 15 kHz; downsampling to 32 kHz with linear interpolation alone aliases content above 16 kHz, while a naive 31-tap stereo FIR takes 62 multiplications per stereo frame.
- **What was done**: `softbr_a2dp_set_sample_rate(32000)` (`prefer_32k`) negotiates 32 kHz SBC when the sink offers it, yielding higher bitpool per unit of air time (bandwidth to ~15 kHz). `btc_lowpass.h` implements a symmetric 31-tap Kaiser-windowed sinc FIR (`beta = 4.55`, cut at 15 kHz for 44.1 kHz input, -40 dB at 17 kHz, -60 dB from 18 kHz) in Q15 (`kBtcLowpassQ15[16]`). It folds symmetric sample pairs (`hist[newer] + hist[older]`) before multiplying so each stereo frame needs only 16 multiplications per channel (~32 total), and its accumulators are guaranteed to fit `int32_t` (sum of tap magnitudes 61,492, max 2.02e9).
- **Effect**: Host-tested; not yet run on hardware in this version (`docs/status.md`); isolated CPU timing not measured.
- **Evidence**: **simulator only**; `UPSTREAM.txt`; `docs/status.md`.
- **Where**: `components/softbr_a2dp/third_party/softbr/p4_bt_classic/src/btc_lowpass.h` `BTC_LOWPASS_TAPS`, `kBtcLowpassQ15`, `btc_lowpass_reset()`, `btc_lowpass_step()`, `components/softbr_a2dp/third_party/softbr/p4_bt_classic/src/btc_l2cap_avdtp.cpp` `select_sbc_from_caps()`, `btc_upper_set_prefer_32k()`
- **Status**: off by default (opt-in via `softbr_a2dp_set_sample_rate(32000)`)

### 26. Integer sine lookup table in a2dp_tone
- **Chips**: C3, C6 (all chips in example)
- **Cost before**: Computing `sinf()` per sample in software floating point on an ESP32-C3 starved the PCM buffer alongside SBC encoding and the link layer, causing 3,478 PCM underruns in 620 s (~5.6/s).
- **What was done**: Replaced per-sample `sinf()` with a 257-entry (`(1 << 8) + 1`) `int16_t` lookup table (`s_sine`, initialised once at boot), indexed by a 32-bit phase accumulator with Q16 linear interpolation (`sine()`).
- **Effect**: Tone generation dropped to 54 ms out of every 5 s (~1.1% CPU) and PCM underruns fell from 3,478 (5.6/s) to 0 in both the 280 s (2026-12-16) and 240 s (2026-12-18) C3-to-C6 runs.
- **Evidence**: **hardware measured** (C3); `docs/peripheral-role.md` ("3-slot packets into the C6", "Both directions after the C3 merge").
- **Where**: `examples/a2dp_tone/main/main.c` `s_sine`, `sine_init()`, `sine()`, `app_main()`
- **Status**: in use (example app)

### 27. Vendored integer OI SBC decoder with zero-heap state and configurable filter history
- **Chips**: all
- **Cost before**: The floating-point reference decoder in `sbc_enc.c` supported only 8 subbands and was unsuited for real-time decoding on FPU-less C3 and C6 chips.
- **What was done**: Vendored Bluedroid's fixed-point OI SBC decoder (`third_party/oi_sbc`) behind `sbc_dec.c` (all modes, 4 and 8 subbands, 4..16 blocks, 16..48 kHz, mSBC) in a zero-heap 1,640-byte `sbc_decoder_t` struct (~750 B stack). `SBC_DECODER_FILTER_BUFFERS` defaults to 16 (minimum RAM); raising it to 27 shifts the synthesis history less often, saving about 1% of decoder time for 352 B more RAM.
- **Effect**: Decodes real-time 44.1 kHz SBC streams cleanly on hardware (C6 sink: 10 min at 223 kbit/s, 0 underruns; C3 sink: 5 min at ~200 kbit/s, 0 underruns). Host tests verify all 256 SBC formats against `sbc_enc.c` and `ffmpeg`.
- **Evidence**: **hardware measured** (C6, C3) and **simulator only** (`test_sbc_dec.c`, `components/softbr_a2dp/test/sink/run.sh`); `docs/peripheral-role.md`.
- **Where**: `components/softbr_a2dp/src/sbc_dec.h` `SBC_DECODER_FILTER_BUFFERS`, `sbc_decoder_t`, `components/softbr_a2dp/src/sbc_dec.c` `sbc_decoder_init()`, `sbc_frame_probe()`, `sbc_decoder_decode()`
- **Status**: in use

### 62. Browsing in the gaps of the music
- **Chips**: all, as a source with `SOFTBR_BROWSING`
- **Cost before**: The bitpool (entry 22) takes what the link carries: 90 % busy with music alone. A device that lists
  folders as fast as it gets answers (4 packets of 3 slots every 40 ms) took half of the link on top, and the control
  took that for a weak link: from bitpool 34 down to 10 to 13 within a minute, and up again only 20 s after the last list.
  A fixed share for browsing (a pause of 87 ms after each answer) ended at bitpool 13 as well.
- **What was done**: While the stream plays, an answer goes when the radio has nothing to send and no packet of music
  waits, or after 1 s. The last acknowledged packet wakes the task that sends it, since the gaps are about 2 ms long.
  A window of 2 s in which one went does not count for the bitpool, except for packets lost in it.
- **The longest wait**: it was 250 ms at first. An answer takes about 40 ms of the link, and at 92 % busy the music needs
  0.5 s to make up for that: the next answer came on top, 11 packets waited, and the 150 ms that a sink buffers ran out
  (4 gaps in 14 rounds of browsing with a C6 as the source at bitpool 42). A model of the queue in the host tests shows
  it and holds the rule to it. To take browsing's share off the bitpool instead was worse on the boards: with the room
  it got, browsing went three times as fast and the bitpool fell from 42 to 10.
- **A gap that nobody sees**: with the longest wait at 1 s the list of 215 took 39 s from a C3. Its link ran empty 45 to 50
  times a second, and the acknowledgement woke the browsing task each time. The encoder, which has the higher
  priority, was already making the next packet for 5 ms, and by the time browsing looked that packet was on its way: in
  no look of about 220 every 2 s was the link idle, and every answer went by the longest wait. So the host's event notes
  that the link ran empty, and one packet on its way after that still counts as idle (`btc_gap_idle`). The C6's encoder
  is quicker, and there browsing found some of the gaps before as well.
- **Effect**: with a device that browses, searches and adds all the time, the bitpool stays where it is with music alone,
  34 from a C3 to a C6 and 42 the other way, and in 22 rounds over 11 minutes no packet was lost, no sink ran dry and
  the sound had no gap. A list of 215 items takes 9 to 10 s from a C3 and 7 to 8 s from a C6, and 1.1 to 1.7 s without
  music; ten items 0.3 to 0.9 s. Cover art follows the same rule: a picture of 15 KB takes 0.6 to 0.8 s without music and 2.5
  to 6.5 s under it, with no packet lost either way. A new picture is announced together with the track it belongs to,
  not on its own before: a controller that starts on the old track's picture would only have to give it up again.
- **Evidence**: **hardware measured** (2026-12-24 and 2026-12-25, both ways), host tests for the rule.
- **Where**: `components/softbr_a2dp/third_party/softbr/p4_bt_classic/src/btc_ertm.h` (`btc_gap_may_send`, `btc_gap_idle`, `BTC_GAP_WAIT_US`), `components/softbr_a2dp/third_party/softbr/p4_bt_classic/src/btc_host.cpp`
  (`cb_gap_may_send`), `components/softbr_a2dp/third_party/softbr/p4_bt_classic/src/btc_rate.h` (`btc_rate_end_shared_window`)
- **Status**: in use

### 63. The bitrate of a stream's first seconds
- **Chips**: all, as a source
- **Cost before**: A stream starts at the configured bitpool (35), a guess. On a link that carries less, the control came
  down when 200 ms of sound waited in the media queue. The controller holds up to 8 media packets more, 100 to 160 ms,
  which nobody counted, so a sink that buffers 150 ms had run dry by then: one gap about 1.5 s after the start, and a jump
  at 4 to 5 s when it dropped what had come late. The same again after every pause and call, as each start guessed anew.
- **What was done**: In the first 5 s all that waits is counted, in the queue and in the controller, for every packet. The
  speaker's absences (60 to 120 ms, every 300 to 410 ms) come and go, so what counts is the least that waited in the last
  0.3 to 0.4 s. If more than 30 ms stay at the best moment, the bitpool goes down by the share of the sound that stayed
  behind and 5 % more. The windows of 2 s do not take it down as well meanwhile, except for packets lost. What 0.4 s have
  shown is little to go by, for two reasons. A link that has only just come up may carry nothing for the first 0.15 s, so
  the share is never taken for more than the whole time since the start shows; without that a link that carries bitpool 23
  went down to 10 and took a minute to come back. And the first way up goes at once as far as the load of three windows
  leaves room, where every later one is a single step. After a pause of up to a minute on the same link the
  stream goes on with the bitpool it had found; later the distance may be another one, and starting anew finds the right
  one sooner than climbing back step by step.
- **Effect**: boards, 12 runs with a sink that looks for breaks in a tone: none in the first 5 s. No packet lost in them or in
  six plain streams. From the
  C6 to the C3 the bitpool is 25 or 17 after 0.4 s and 23 or 20 from 10 s on, from the C3 to the C6 28 in most runs and 23
  or 25 for the first 10 s in two; it is kept over pauses. In the model of a link with a sink that buffers 150
  ms, a link that carries three quarters of what the stream starts with plays without a gap, where there were one or
  two; below that one gap is left instead of two. Absences of 120 ms every 410 ms take nothing down, whenever in their
  rhythm the stream starts.
- **Evidence**: **hardware measured** (2026-12-25), **simulator** (`test_rate_at_the_start`; 33 faults planted in the rule
  each make it fail).
- **Where**: `components/softbr_a2dp/third_party/softbr/p4_bt_classic/src/btc_rate.h` (`btc_rate_start_watch`,
  `btc_rate_resume`), `components/softbr_a2dp/third_party/softbr/p4_bt_classic/src/btc_host.cpp` (the stream task)
- **Status**: in use. Since 2026-12-26 the windows of the start count towards the first way up as long as no sound has stayed
  behind, so it comes about 6 s after the start: a C3 that begins at bitpool 26 is at 37 after 10 s on a good link

### 65. A link that stands still is not a slow link
- **Chips**: all, as a source
- **Cost before**: For a role switch or a new key encryption pauses, and with it all music, for 0.05 to 0.4 s. The rate control
  saw the sound pile up and went down to bitpool 10, where it stayed for 35 s.
- **What was done**: The host notes when a pause for one of the two begins and ends. With the first packet after it all
  measurements start again as at the start of a stream (entry 63), except that what waits by then is taken as given: it
  only has to get less. A loss in that window does not count either. For the same reason a queue that fills up in the first
  seconds is handled by one of the two rules only (`btc_rate_queue` or `btc_rate_start_watch`), not by both in turn, and
  the way up after it is the quick one of a start.
- **Effect**: in the model a link that carries 240 packets a second keeps bitpool 42 through a standstill of up to 0.7 s,
  where it went down to between 10 and 28. On the boards, 0.25 to 0.3 s around a role switch: bitpool 28 throughout from
  the C3 to the C6 and 20 to 28 back, nothing lost (`docs/peripheral-role.md`, R8 to R13).
- **Evidence**: **hardware measured** (2026-12-25), **simulator** (`test_rate_at_the_start`; 50 faults planted in this rule
  and entry 63's each make it fail).
- **Where**: `components/softbr_a2dp/third_party/softbr/p4_bt_classic/src/btc_rate.h` (`btc_rate_stood_still`), `btc_host.cpp`
  (`note_standstill`)
- **Status**: in use

### 67. A source that is the peripheral asks how many of its answers were empty
- **Chips**: all, as a source and the peripheral of the link (a speaker connected to us, or a role switch)
- **Cost before**: The rate control took a link for busy while the controller held any media packet. As the peripheral it
  holds each one for up to two exchanges longer than sending takes: nothing goes out before the central's next packet, and
  the acknowledgement comes with the one after. At bitpool 28 it read 99 % where three exchanges in four carried something,
  and the bitpool went down to 23 and 17 on a link with room to spare.
- **What was done**: The engine counts its answers, and those that were empty because nothing waited
  (`BR_VS_GET_LOAD`). The host asks at the start of a window of 2 s, which clears the counts, and again 150 ms before its
  end. The share of answers that carried something is the load, unless the old measure is lower: a central that has little
  to do asks less often, and then the count says too much. Fewer than 50 answers in a window count as no answer. As the
  central the counts are 0 and the old measure stays.
- **Effect**: C6 source to C3 sink after a role switch, 110 s each: bitpool 28 with 75 to 77 % load, where the version
  before went down to 17 within 20 s in one run and to 23, then 17, in the other. No packet lost in any of them. A C3 source
  that the C6 paged keeps 25 to 42. In the model of a link with exchanges of 3.75 ms it settles at bitpool 42 instead of
  34 or 20, with 5 ms at 34 instead of 28, with 7.5 ms at 17 to 20 instead of 13 to 15.
- **Evidence**: **hardware measured** (2026-12-25), **simulator** (`test_rate_when_asked`; `sim_duplex --paced` compares the
  counts with the packets on the air)
- **Where**: `components/softbr_a2dp/third_party/softbr/br_ll/br_slave.c` (`sl_link_done`),
  `components/softbr_a2dp/third_party/softbr/p4_bt_classic/src/btc_rate.h` (`btc_rate_busy`), `btc_host.cpp` (`ask_load`)
- **Status**: in use

### 68. Sound that waits is kept encoded (BTC_MEDIA_AHEAD_MS)
- **Chips**: all, as a source
- **Cost before**: The encoder waited until each packet's deadline to encode 2 to 15 SBC frames at once. The PCM ring
  therefore had to hold the full cushion for writer stalls at 176 bytes per ms (32 KB standard, 13 KB low for only
  75 ms), and the stream task kept a 512-byte packet buffer on its stack.
- **What was done**: `btc_media_queue_t` tracks `ahead` packets at the tail of the queue whose deadline has not arrived,
  plus an open packet filled one SBC frame at a time between deadlines when `BTC_MEDIA_AHEAD_MS` is non-zero (coded SBC
  takes about 29 bytes per ms). Deadlines release an ahead packet once primed, or insert a silence packet before the
  ahead/open packets with `btc_media_queue_insert_due` while priming (made by `sbc_encode_silence`, apart from the filter
  state, which belongs to sound that goes out later). Packets are built directly in their queue slot,
  removing the 512-byte `sbc_pkt` stack buffer. Rate control, diagnostics and wake-ups count due packets only, while
  priming, drift control and `pcm_fill_frames` count ring plus open plus ahead samples. `ring_clear` drops ahead and
  open packets through an atomic generation handshake without losing samples written after the clear.
- **Effect**: In `SOFTBR_MEMORY_LOW` (without AAC), the PCM ring drops from 3328 frames (13.3 KB) to 1024 frames (4.1 KB)
  and the media queue goes from 12 to 16 slots (+2.1 KB) with 100 ms encoded ahead: about 7.0 KB less heap while
  surviving a 110 ms writer stall without a gap (previously 75 ms). It also uses 512 B less stack on `btc_sbc`. With
  `BTC_MEDIA_AHEAD_MS` at its default 0, the ahead path compiles out.
- **Evidence**: **hardware measured**: C3 to C6 and C6 to C3 in the low setting, four runs of a minute with nothing lost and no
  gap; a C3 application with 250 ms encoded ahead that also reads an SD card and refreshes a display, 90 s at a time without
  a gap. `test_media_ahead.cpp` (random operations against a model of the queue, stalls on a simulated clock).
- **Where**: `components/softbr_a2dp/third_party/softbr/p4_bt_classic/src/btc_media_queue.h`,
  `components/softbr_a2dp/third_party/softbr/p4_bt_classic/src/btc_host.cpp` (`stream_worker_task`, `encode_one_frame`,
  `ring_clear`, `wait_for_room`), `components/softbr_a2dp/third_party/softbr/br_ll/softbr_memory.h`
- **Status**: in use (default off; on in `SOFTBR_MEMORY_LOW`)

---

## Sink buffering and output

### 28. Sink jitter buffer with linear-interpolation drift correction
- **Chips**: all
- **Cost before**: Crystal frequency mismatch between source and sink (20 to 100 ppm on typical crystals, up to several hundred ppm on phones) drains or overflows an uncorrected buffer within minutes to hours; dropping or duplicating whole samples creates audible clicks. In the initial implementation, pausing the drift accumulator during an active slew capped effective correction at ~940 ppm for a 1,000 ppm limit, letting a 950 ppm skew drift 37 ms from target.
- **What was done**: `sink_jbuf.c` primes to `target_ms` (default 150 ms) with a 64-frame fade-in (`SINK_JBUF_FADE`), tracks average fill with a 2,000 ms time constant (`SINK_JBUF_AVG_MS`), and applies proportional drift steering (`SINK_JBUF_BAND_MS = 20 ms`, `SINK_JBUF_DEADBAND_MS = 1 ms`, default `max_ppm = 1000`). Rather than dropping or repeating samples abruptly, it inserts or removes one frame across `SINK_JBUF_SLEW = 64` output frames using Q15 linear interpolation. The accumulator counts drift on every frame, including during active slews.
- **Effect**: In host tests (`test_sink_jbuf.c`), a source 300 ppm fast or slow with packets delayed up to 80 ms streams for 1 simulated hour with 0 underruns and average fill within 9 ms of target. At 950 ppm skew, average fill stays within 22 ms of target (vs 37 ms when the accumulator paused during slews). On hardware, 0 sink underruns in 10-minute C3-to-C6 and 5-minute C6-to-C3 streams.
- **Evidence**: **hardware measured** (C6, C3) and **simulator only** (`test_sink_jbuf.c`); `components/softbr_a2dp/docs/sink.md`.
- **Where**: `components/softbr_a2dp/src/sink_jbuf.h` `SINK_JBUF_PACKET_MAX`, `SINK_JBUF_SLEW`, `SINK_JBUF_BAND_MS`, `SINK_JBUF_DEADBAND_MS`, `SINK_JBUF_AVG_MS`, `SINK_JBUF_FADE`, `SINK_JBUF_PPM_MAX`, `sink_jbuf_t`, `components/softbr_a2dp/src/sink_jbuf.c` `sink_jbuf_init()`, `sink_jbuf_read()`, `steer()`, `track()`
- **Status**: in use

### 79. PCM copied in runs
- **Chips**: all (measured on the C3 and the C6)
- **Cost before**: The jitter buffer of a sink and the PCM ring of a source moved one stereo frame at a time and looked at
  the ring's end, the fill level, the volume and the drift correction for each.
- **What was done**: `sink_jbuf_read` works out how many frames can go as they are until the next correction, the end of
  the ring or the last frame, and copies them with `memcpy`. The drift is counted on for all of them at once. The source's
  ring does the same between two ends of the ring. The multiplication in the SBC synthesis is one `mulh` where the
  decoder's portable C code used four of 16 bits; the result is the same.
- **Effect**: the library's own part of a sink (jitter buffer, output) went from 1.8 to 0.6 % of a C6 and from 3.6 to 2.0 %
  of a C3, the SBC decoder from 10.1 to 8.7 % and from 12.3 to 11.0 %. The host part of a source, which holds its ring,
  went from 4.2 to 2.3 % of a C3.
- **Evidence**: **hardware measured** (2026-12-29, `tools/profile.py`); `test_sink_jbuf.c`
- **Where**: `components/softbr_a2dp/src/sink_jbuf.c` (`plain_frames`),
  `components/softbr_a2dp/third_party/softbr/p4_bt_classic/src/btc_host.cpp`,
  `components/softbr_a2dp/third_party/oi_sbc/srce/synthesis-dct8.c`
- **Status**: in use

### 29. Split decode/output locking and I2S DMA buffering in the sink runtime
- **Chips**: all
- **Cost before**: Sharing one mutex across SBC frame decoding and output reads would stall the output task (due every ~5 ms) whenever a media packet took several milliseconds to decode; small I2S buffers would underrun when radio interrupts or the engine task preempted the output task.
- **What was done**: `softbr_a2dp_sink.c` separates `rx_mtx` (media parser, SBC decoder, format state) from `jb_mtx` (jitter buffer ring). The output task runs at priority 18 (`OUT_PRIO`, below the radio engine but above the priority-10 host event task) and acquires only `jb_mtx` for the block copy. I2S uses 4 DMA descriptors of 240 frames (`I2S_DESC = 4`, `I2S_FRAMES = 240`, 20 ms at 48 kHz / 22 ms at 44.1 kHz, 3.8 KB RAM) to ride out radio bursts.
- **Effect**: Hardware measured on C6 (I2S and USB) and C3 (USB): 0 sink buffer underruns across 10-minute and 5-minute streams (isolated lock-wait latency not separately measured).
- **Evidence**: **hardware measured**; `docs/peripheral-role.md`.
- **Where**: `components/softbr_a2dp/src/softbr_a2dp_sink.c` `rx_mtx`, `jb_mtx`, `OUT_PRIO`, `I2S_DESC`, `I2S_FRAMES`
- **Status**: in use

### 30. CRC-framed sink USB PCM output with 4-bit nibble CRC table
- **Chips**: all
- **Cost before**: Sending raw PCM over a shared USB-Serial-JTAG console port mixes audio bytes with ESP-IDF log text and gives no way to detect dropped or corrupted blocks; a full 256-entry CRC-16 table costs 512 B while a bit-by-bit loop is slow at 176.4 KB/s stereo PCM.
- **What was done**: `sink_usbpcm.c` frames each block with a 16-byte little-endian `"SBRP"` header (frame count, channels, gap flag, rate, sequence number, and CRC-16/CCITT-FALSE), transmitting native little-endian `int16_t` samples directly without byte swapping. `sink_usbpcm_crc16()` uses a 4-bit nibble lookup table `k_crc4[16]` (32 B of table, about 10 cycles per byte). The sink runtime buffers 8 blocks (`USB_TX_BUF = 8320 B`, ~46 ms at 44.1 kHz) and atomically counts any block the USB driver cannot take whole (`usb_dropped`). `tools/sink_capture.py` resynchronises on `"SBRP"` + CRC and turns lost blocks into silence (marking them with `--marks` so USB losses are separated from radio losses).
- **Effect**: Verified in host tests (`test_sink_usbpcm.c`) and used to record clean 440.00 Hz tones on C3 and C6 hardware (note: USB host bursts still dropped 98 to 292 blocks per 4 to 5 minute recording out of ~51,460 blocks when the driver TX ring filled, counted apart from link stats).
- **Evidence**: **hardware measured** and **simulator only** (`test_sink_usbpcm.c`); `docs/peripheral-role.md`.
- **Where**: `components/softbr_a2dp/src/sink_usbpcm.h` `SINK_USBPCM_HEADER`, `SINK_USBPCM_FRAMES_MAX`, `sink_usbpcm_header()`, `components/softbr_a2dp/src/sink_usbpcm.c` `k_crc4`, `sink_usbpcm_crc16()`, `components/softbr_a2dp/src/softbr_a2dp_sink.c` `USB_TX_BUF`, `usb_dropped`
- **Status**: in use (when `SOFTBR_A2DP_SINK_OUT_USB` is enabled)

### 31. Credit-paced USB-Serial-JTAG PCM intake in a2dp_wav
- **Chips**: all (example app)
- **Cost before**: ESP-IDF's `usb_serial_jtag` driver provides no USB backpressure and silently drops incoming bytes past its 8 KB RX ring; `tools/play_wav.py` pushed a 30 s WAV file in 6 s and the board kept only one fifth of it.
- **What was done**: `examples/a2dp_wav` allocates an 8,192 B RX ring (`RX_RING`) and emits atomic `"\nSBRK <bytes>\n"` credit lines via `usb_serial_jtag_write_bytes()` every 2,048 B (`CHUNK`), at track end, and every 20 ms while idle so a lost credit cannot stall the transfer. `tools/play_wav.py` keeps at most `WINDOW = 6144` bytes in flight ahead of the last received credit. See hardware-hacks.md #55 "Credit-paced USB-Serial-JTAG intake in a2dp_wav".
- **Effect**: A 30 s 44.1 kHz WAV track streamed in real time (30 s wall time, 0 PCM underruns on C3; 4 underruns on S3) to a pair of commercial headphones on C3, S3, and C6 boards.
- **Evidence**: **hardware measured** (originally measured in an earlier version of the code); `docs/status.md`.
- **Where**: `examples/a2dp_wav/main/main.c` `RX_RING`, `CHUNK`, `send_credit()`, `play_track()`, `tools/play_wav.py` `WINDOW`, `reader()`, `send()`
- **Status**: in use (example app)

---

## Paging and connection setup

### 32. Speculative N=1 FHS with 250 us page-answer windows (spec_fhs, fast_win_us)
- **Chips**: all
- **Cost before**: Waiting for an ID-answer RX report (~1.2 ms after the ID on C6) missed the N = 1 master page-response slot at 1.25 ms, so N = 1-only headsets never accepted the FHS and never connected. Shortening the ID-answer window below 250 us lost answers on C6.
- **What was done**: With `spec_fhs = true` (default), `spec_build()` prebuilds and queues the N = 1 FHS TX/RX pair (`tx_clk + 4`) immediately behind every page ID pair, and `page_id_build()` sets `allow_short = true` with `fast_win_us = 250 us` (bypassing C6's `BR_RX_MIN_US = 500 us` floor; see hardware-hacks.md #15). Note minor source conflict: the comment in `br_engine.h` `br_knobs_t` says `fast_win_us` defaults to 150, while `br_engine.c` `br_engine_init()` initialises it to 250 us.
- **Effect**: Connected three commercial devices on hardware, one of them N = 1-only (2026-11-27). Trade-off on C6 central: the speculative FHS's own ACK window does not set `allow_short`, so C6's 500 us floor causes ~160/s page IDs to be refused (2,641 refused in 16.5 s, leaving 480 page IDs/s out of 800 frames/s).
- **Evidence**: **hardware measured** (2026-11-27, 2026-12-16) and **simulator only** (`docs/stage3-paging.md`); `docs/peripheral-role.md` ("Items refused while the C6 pages").
- **Where**: `components/softbr_a2dp/third_party/softbr/br_ll/br_engine.c` `br_engine_init()`, `spec_build()`, `page_id_build()`, `br_i_schedule_next_step()`, `components/softbr_a2dp/third_party/softbr/br_ll/br_engine.h` `br_knobs_t`
- **Status**: in use

### 33. Page lookahead pipelining (page_ahead, M2)
- **Chips**: all (requires radio holding >= 2 pairs in flight)
- **Cost before**: Waiting for a page ID's RX report before queueing the next ID required completion latency below ~220 us; from 250 us latency upward in `host/sim_c3.c` (`docs/stage3-sweep.md`), the page train dropped to one ID every two frames and failed to connect (`5502 ms` timeout).
- **What was done**: Under `page_ahead = true` (M2, default on), whenever a page ID is queued without a speculative FHS shadowing the next frame, `br_engine.c` immediately queues the following page ID pair (`ahead_active`) at `tx_clk + 4` while the first pair is still in flight.
- **Effect**: In `sim_c3` R1 paging sweeps (`docs/stage3-paging.md`), moving from 1 pair to 2 or 3 pairs with `page_ahead` lifted normal R1 paging at +600 us latency (3 attempts, adaptive, lead 192 us) from 23/38 to 38/38, and at C3 arbiter lead (1,587 us) from 31/38 (5,157 ms median) to 38/38 (or 34/38 at 802 ms median with default policy and 3 pairs).
- **Evidence**: **simulator only** (`docs/stage3-paging.md`, `docs/stage3-sweep.md`; originally measured in an earlier version of the code); `UPSTREAM.txt`.
- **Where**: `components/softbr_a2dp/third_party/softbr/br_ll/br_engine.c` `br_engine_init()`, `br_i_schedule_next_step()`, `components/softbr_a2dp/third_party/softbr/br_ll/br_engine_int.h` `br_engine`
- **Status**: in use

### 34. Adaptive speculative FHS with train-position focus (spec_adaptive)
- **Chips**: all
- **Cost before**: Running `spec_fhs` continuously halves the page ID rate (every ID is paired with a shadow FHS frame), reducing connect rates under added radio latency (in `sim_c3` with +600 us latency, 3 attempts, lead 192 us, pipe 2: 22/38 normal R1 and 20/38 N = 1 speakers).
- **What was done**: With `spec_adaptive = true` and `spec_fhs = false`, the engine pages at full ID rate without speculative FHS. If a device answers an ID but accepts none of the FHS retries at N >= 2, `spec_learn()` turns on `spec_learned` for that peer and focuses paging onto the single answering train position (`focus_pos`, since central and peripheral scan clocks advance together), retaining the learned peer state across attempts.
- **Effect**: In `sim_c3` R1 sweeps (`docs/stage3-paging.md`, +600 us latency, 3 attempts, pipe 2): at lead 192 us, normal R1 rose from 22/38 to 38/38 and N = 1 from 20/38 to 33/38; at C3 arbiter lead 1,587 us, normal R1 rose from 30/38 to 38/38 and N = 1 from 20/38 to 33/38. No port turns it on: `br_engine_set_spec_adaptive()` is called only by `host/sim_c3.c` `main()` (`--adaptive`), so it is off on hardware.
- **Evidence**: **simulator only** (`docs/stage3-paging.md`, `host/sim_c3.c`; originally measured in an earlier version of the code); `UPSTREAM.txt`.
- **Where**: `components/softbr_a2dp/third_party/softbr/br_ll/br_engine.c` `spec_on()`, `spec_learn()`, `page_id_build()`, `br_engine_hci_from_host()`, `br_engine_set_spec_adaptive()`, `components/softbr_a2dp/third_party/softbr/br_ll/br_engine.h` `br_knobs_t`
- **Status**: off by default

### 35. Speculative-FHS alias detection and suspension (spec_suspended, M5)
- **Chips**: all
- **Cost before**: A page-scanning peer that answered the speculative FHS's access code as if it were an ID looked identical to an FHS ACK (because the N = 1 response channel of X equals the page channel of X + 1). That stole every real ID answer and caused permanent paging failure (`FAIL` in `sim_c3 --alias --n1`, `docs/stage3-sweep.md`).
- **What was done**: An unconfirmed speculative hit (no ID answer heard first) sets `blind_unconfirmed` and runs a 16-POLL blind round; if unanswered, it returns to paging instead of failing the connection. After `BR_SPEC_ALIAS_LIMIT = 2` unanswered blind rounds in one page attempt, `spec_suspended` disables the speculative FHS for the remainder of the attempt.
- **Effect**: In `host/sim_c3.c --alias --n1`, paging changed from permanent failure to connecting in 502 ms.
- **Evidence**: **simulator only** (`host/sim_c3.c`, `host/Makefile`; originally measured in an earlier version of the code); `UPSTREAM.txt`.
- **Where**: `components/softbr_a2dp/third_party/softbr/br_ll/br_engine.c` `BR_SPEC_ALIAS_LIMIT`, `spec_on()`, `br_i_schedule_next_step()`
- **Status**: in use

### 36. Centred page subtrain ordering around CLKE[16:12]
- **Chips**: all
- **Cost before**: Sweeping Train A linearly from index 0 when the peer's clock offset is known from inquiry spends slots on outer frequencies before reaching index 8 (`CLKE[16:12]`), where the peer is listening.
- **What was done**: `page_id_build()` orders the four 8-frequency subtrains via `s_map[4][8]` so subtrain S0 visits Train A indices `4..11` (centred +-4 around `CLKE[16:12]`) first, S1 visits outer indices `0..3, 12..15`, and S2/S3 mirror the same ordering on Train B.
- **Effect**: In `sim_duplex`, paging with the inquiry clock offset connects in 0.05 s; isolated gain over linear order is not separately measured.
- **Evidence**: **hardware measured** (active on all paging links) and **simulator only** (`docs/peripheral-role.md`).
- **Where**: `components/softbr_a2dp/third_party/softbr/br_ll/br_engine.c` `page_id_build()`, `s_map`
- **Status**: in use

### 37. C3/S3 multi-pair radio pool (CONFIG_SOFTBR_RW_POOL_PAIRS)
- **Chips**: C3, S3
- **Cost before**: With a single TX/RX pair in flight, an ESP32-C3 paged at 267 pairs/s (4,401 pairs in 16.5 s vs C6's 640 sent / ~800 offered per second) and could not pipeline `page_ahead` or `spec_fhs` (scoring 0/38 on N = 1 speakers at 1,587 us arbiter lead in `docs/stage3-paging.md`).
- **What was done**: Expanded `br_c3_radio.c` to a pool of up to 4 TX/RX pairs (`CONFIG_SOFTBR_RW_POOL_PAIRS`, default 2), each owning a dedicated Control Structure (`CS[2k]`, `CS[2k+1]`), frequency-table slot (`EM_FT[1..8]`), TX descriptor and EM buffer, arbiter element, end-timer slot, and generation tag. With >= 2 pairs, `c3_frm_cbk()` can also push RX completion to the engine immediately on RX IRQ before the format-29 item finishes aborting (entry 8).
- **Effect**: In `sim_c3` (`docs/stage3-paging.md`, 1,587 us lead, +600 us latency, 3 attempts, adaptive), moving from 1 pair to 2 pairs lifted normal R1 from 31/38 to 38/38 and N = 1 speakers from 0/38 to 33/38. On hardware, 2 pairs ran with 0 baseband errors during paging and streaming on C3 and S3 (2026-12-09 and 2026-12-18). Three pairs asserted `sch_prog.c 560/563` on 2026-12-05 and have not been re-tested on hardware since the re-abort and prefetch-gap fixes.
- **Evidence**: **hardware measured** (1 and 2 pairs on C3/S3; 3 pairs asserted on 2026-12-05, measured in an earlier version of the code) and **simulator only** (`docs/stage3-paging.md`); `components/softbr_a2dp/Kconfig`.
- **Where**: `components/softbr_a2dp/port/rwbt/br_c3_radio.c` `C3_POOL_MAX_PAIRS`, `C3_POOL_MAX_SLOTS`, `C3_POOL_DEFAULT_PAIRS`, `CONFIG_SOFTBR_RW_POOL_PAIRS`, `c3_frm_cbk()`, `components/softbr_a2dp/Kconfig`
- **Status**: in use (default 2 pairs; 3 and 4 pairs open on hardware)

### 38. Peripheral ID-window early end at length byte and slot-grid fallback
- **Chips**: C6 (ID length limit); all (engine slot-grid fallback)
- **Cost before**: On C6, a peripheral scan window receiving an ID packet stayed on air until P + 433..449 us (length byte 44 for GIAC, 46 for derived LAPs), leaving too little time to retune and restart the timeline for the 625 us answer. On slower radios unable to meet 625 us scan turnaround, every scan answer would be missed.
- **What was done**: `br_c6_schedule_rx_reply()` sets `ls[2]` length cap to `BR_RX_REPLY_ID_LEN = 1` on `id_only` scan windows. Because C6 drops packets whose length byte exceeds the cap right after the length byte (probe P13), reception ends at P + 57 us with the access address plus one sync-word byte, and `sl_sync_ok()` checks those 40 of 64 sync bits. In `br_slave.c`, if any radio reports an ID answer skipped/late, `sl_answer_late()` switches scanning to the central's learned 1.25 ms slot grid (`SL_GRID_US = 1.28 s`, `SL_GRID_WIN_US = 40 us`) so the next arrival can be answered with a pre-queued TX item. See hardware-hacks.md #16 and #68.
- **Effect**: On C6 hardware, an ESP32-C3 central found the C6 in 4 of 4 inquiries (52 IDs heard, 51 answered in 45 s) and established 27 of 27 paged links (15/15 page IDs answered and 15/15 FHS acknowledged in the 280 s run). Slot-grid fallback is verified in `sim_duplex`.
- **Evidence**: **hardware measured** (C6 early ID end) and **simulator only** (slot-grid fallback); `docs/peripheral-role.md` ("On the ESP32-C6"); `docs/re/c6-slave-timing.md` section 12 (P13).
- **Where**: `components/softbr_a2dp/third_party/softbr/c6/main/br_c6_radio.c` `BR_RX_REPLY_ID_LEN`, `br_c6_schedule_rx_reply()`, `components/softbr_a2dp/third_party/softbr/br_ll/br_slave.c` `SL_GRID_US`, `SL_GRID_WIN_US`, `sl_sync_ok()`, `sl_scan_arm()`, `sl_answer_late()`
- **Status**: in use

---

### 60. A search that finds a device in a tenth of the time
- **Chips**: all
- **Cost before**: A device was found after 1 s on average in the simulator, and some never (`docs/hardware-hacks.md` 108).
  Then each device's name cost a connection of about a second.
- **What was done**: The 32 inquiry frequencies in an order that suits radios with one ID in 2.5 ms; the first ID is
  answered at once by the searched board (a random wait first, as Bluetooth 1.1 had it, doubled the time); names from the
  extended inquiry response, so `softbr_a2dp_scan` connects only to devices that sent none.
- **Effect**: found after 0.07 s (C6) and 0.33 s (C3 as the searched one) on average, with the name.
- **Evidence**: **simulator** (`sim_duplex --search`), **hardware measured** for the names (`docs/hardware-hacks.md` 109).
- **Where**: `components/softbr_a2dp/third_party/softbr/br_ll/br_engine.c` (`inq_place`),
  `components/softbr_a2dp/third_party/softbr/br_ll/br_slave.c` (`sl_scan_done`),
  `components/softbr_a2dp/third_party/softbr/p4_bt_classic/src/btc_eir.h`
- **Status**: in use

## Power

### 61. Sniff mode: an idle link meets twice a second
- **Chips**: all
- **Cost before**: Connected headphones or a phone kept the radio busy while nothing played: the peripheral opened a
  window in every slot of the central, up to 800 a second, and the central sent a POLL every 25 ms.
- **What was done**: Sniff mode (Core Spec Vol 2 Part B 8.7), asked for by either side. Between meetings the engine sets one
  timer and queues nothing, so the controller's own sleep applies. A lost packet is tried again in the same meeting (4
  slots); data that is answered with data goes on in it instead of waiting for the next one, for which we ask for 8 more
  slots after data (phones ask for 1): a C3 as the peripheral hears every fourth slot only.
- **Effect**: with 500 ms, 2 meetings of at most 4 windows a second. A volume and the key pressed in answer to it take
  0.6 to 1 s then, music starts after 0.1 to 0.4 s.
- **Evidence**: **simulator** for the windows (`sim_duplex --sniff`), **hardware measured** for the delays
  (`docs/peripheral-role.md` "Sniff mode"). The current was not measured.
- **Where**: `components/softbr_a2dp/third_party/softbr/br_ll/br_engine.c` (`sniff_pick`), `components/softbr_a2dp/third_party/softbr/br_ll/br_slave.c`,
  `components/softbr_a2dp/third_party/softbr/p4_bt_classic/src/btc_lmp.cpp` (`sniff_tick`)
- **Status**: in use when the other device asks; ours after `softbr_a2dp_set_sniff`

## Memory and build

### 39. Generated flash-resident lookup tables (BR_CONST_TABLES, gen_br_tables.c)
- **Chips**: all
- **Cost before**: Runtime lookup tables in `br_air.c` (`g_crc_step[256]`, `g_rev8[256]`, `g_whiten_bits8[128]`, `g_whiten_next[128]`: 1,024 B) and `br_crypto.c` (`g_exp45[256]`, `g_log45[256]`, `g_e0_fsm[256]`, `g_e0_fsm2[4096]`: 4,864 B) consumed 5,888 B (~5.9 KB) of internal RAM and required startup initialisation loops.
- **What was done**: `components/softbr_a2dp/tools/gen_br_tables.c` (invoked by `components/softbr_a2dp/tools/gen_br_tables.sh`) includes `br_air.c` and `br_crypto.c` with `BR_CONST_TABLES` undefined, runs their exact initialisation loops, and emits `static const` headers `br_air_tables.h` and `br_crypto_tables.h`. Building with `-DBR_CONST_TABLES=1` places those 5.9 KB in flash, turns the init functions into no-ops, and omits `crc16_bit_by_bit()`. (Note: `g_e0_spread[256]`, 1,024 B, added later for `e0_run`, stays in RAM.)
- **Effect**: Saves 5,888 B (~5.9 KB) of internal RAM; flash-cache impact on packet build speed is not separately measured in the sources.
- **Evidence**: **static analysis only** (exact table sizes in source and `components/softbr_a2dp/docs/options.md`).
- **Where**: `components/softbr_a2dp/tools/gen_br_tables.c` `print_u8()`, `print_u16()`, `main()`, `components/softbr_a2dp/tools/gen_br_tables.sh`, `components/softbr_a2dp/third_party/softbr/br_ll/br_air.c` `crc16_bit_by_bit()`, `byte_tables_init()`, `g_crc_step`, `g_rev8`, `g_whiten_bits8`, `g_whiten_next`, `components/softbr_a2dp/third_party/softbr/br_ll/br_crypto.c` `init_saferp_tables()`, `e0_init_fsm()`, `g_exp45`, `g_log45`, `g_e0_fsm`, `g_e0_fsm2`, `components/softbr_a2dp/third_party/softbr/br_ll/br_air_tables.h`, `components/softbr_a2dp/third_party/softbr/br_ll/br_crypto_tables.h`
- **Status**: gone since 2026-12-28 together with `BR_CONST_TABLES` and the generator: the code no longer has these tables (entry 77). It had saved 1.5 KB since the E0 tables became smaller (entry 75)

### 40. IRAM placement of hot radio code, interrupts, and earlier C3 linker-fragment trial
- **Chips**: C3, S3, C6
- **Cost before**: On an ESP32-C3, a full DH3 build from flash took ~650 us (`br_engine.c` `br_i_schedule_next_step()`), and running radio or `gptimer` interrupt handlers from flash caused cache-disabled crashes during NVS bond writes (hardware-hacks.md #60 and #72).
- **What was done**: (1) In the current codebase, hot interrupt and cipher paths are placed in RAM with `IRAM_ATTR` / `DRAM_ATTR`: `br_fast.h`/`br_fast.c` (`BR_ISR_CODE`, `BR_ISR_TABLE`, `always_inline` `br_pkt_has_crc` and `br_pkt_slot_count`), `br_slave.c` (`sl_sync_ok`, `br_engine_peek`, `br_engine_pick_reply`), `br_crypto.c` (`e0_run`), C6 `br_c6_radio.c` (`phy_hook`, `reply_on_end`, `early_look`, `cut_arm`, `cut_now`, `reply_move`) and `br_c6_core.c` (`br_c6_reply_kick_isr` calling `r_npl_funcs` directly instead of flash-resident `r_ble_ll_event_send`), and C3/S3 `br_c3_radio.c` ISRs with compile-time enforced `CONFIG_GPTIMER_CTRL_FUNC_IN_IRAM=y` and `CONFIG_GPTIMER_ISR_IRAM_SAFE=y`. `sbc_enc.c` also provides opt-in `SBC_ENC_IN_IRAM=1` (entry 20). (2) In an earlier version of the code, a C3 linker-fragment IRAM trial (labelled `M3` in those earlier notes) placed engine code in IRAM; no `.lf` linker fragment is present in the current repository. See hardware-hacks.md #60 and #72 "C6 radio interrupt path kept in RAM".
- **Effect**: In that earlier version of the code, the C3 IRAM linker-fragment build measured a 466 us DH3 build on hardware (vs ~650 us baseline in `br_engine.c` `br_i_schedule_next_step()`, though no like-for-like flash figure from that trial was recorded). On C6, `e0_run` in IRAM (with locals and spread table, entry 17) measured 237 us for 192 B, and keeping the C6 interrupt path in RAM eliminated cache errors on bond writes (2026-12-16). In that earlier version, `M3` denoted the IRAM linker-fragment trial, whereas `M3` denotes `fast_pick` in `UPSTREAM.txt` and `br_engine.c` (entry 10).
- **Evidence**: **hardware measured** (C3 linker-fragment trial measured in an earlier version of the code); `docs/hardware-hacks.md` #60, #72.
- **Where**: `components/softbr_a2dp/third_party/softbr/br_ll/br_fast.h` `BR_ISR_CODE`, `BR_ISR_TABLE`, `br_pkt_has_crc()`, `br_pkt_slot_count()`, `components/softbr_a2dp/third_party/softbr/br_ll/br_fast.c` `br_fast_rx_decode()`, `br_fast_tx_set_header()`, `components/softbr_a2dp/third_party/softbr/br_ll/br_crypto.c` `e0_run()`, `components/softbr_a2dp/third_party/softbr/c6/main/br_c6_radio.c` `BR_C6_ISR_CODE`, `reply_move()`, `reply_on_end()`, `early_look()`, `cut_arm()`, `cut_now()`, `phy_hook()`, `components/softbr_a2dp/third_party/softbr/c6/main/br_c6_core.c` `br_c6_engine_isr()`, `br_c6_reply_kick_isr()`, `components/softbr_a2dp/port/rwbt/br_c3_radio.c` `CONFIG_GPTIMER_CTRL_FUNC_IN_IRAM`, `CONFIG_GPTIMER_ISR_IRAM_SAFE`, `c3_frm_cbk()`, `end_tmr_cb()`, `drain_rx_descs_isr()`, `err_filter()`, `arb_start_cb()`
- **Status**: in use (`IRAM_ATTR` on radio ISRs and `e0_run`); tried and dropped (whole-engine C3 linker fragment absent from current repo)

### 69. C3/S3: the controller's BLE code in flash, and room for one BLE activity
- **Chips**: C3, S3 (measured on the C3)
- **Cost before**: `libbtdm_app.a` marks nearly all of its code as IRAM, which is heap on these chips, and 20 KB of that is for
  BLE connections, advertising and scans. Soft-BR never runs it. The controller also takes heap at its start for six BLE
  activities (828 bytes and more each) and a list of heard advertisers.
- **What was done**: `port/rwbt/linker.lf` places the eight objects concerned (`lld_con`, `lld_adv`, `lld_scan`,
  `lld_per_adv`, `lld_sync`, `lld_test`, `llm_scan`, `llc_con_upd`) in flash (`SOFTBR_BLE_CODE_IN_FLASH`).
  `tools/pio_ble_to_flash.py` does the same to the linker script of a PlatformIO build. `softbr_port_start` starts the
  controller with `ble_max_act = 1` and `normal_adv_size = 10`, without the filter for mesh advertisers and without BLE 5.
- **Effect**: IRAM code of a C3 source 96,472 to 79,484 bytes. 7.5 KB less heap taken by the controller than with ESP-IDF's
  default settings, 9 KB less with Arduino's.
- **Evidence**: **hardware measured** on the C3: music as before, searches, calls and music in both roles.
- **Where**: `components/softbr_a2dp/port/rwbt/linker.lf`, `port.cmake` (`PORT_LDF`), `softbr_port_rw.c`,
  `components/softbr_a2dp/CMakeLists.txt`, `Kconfig`, `tools/pio_ble_to_flash.py`
- **Status**: in use, on by default

### 41. Role-conditional compilation, split heap allocations, and on-demand engine storage
- **Chips**: all
- **Cost before**: Including sink protocol paths in a source-only build wasted flash; embedding `media_q` (16 KB) inside `BtcRuntime` forced a sink to allocate it; allocating `BtcRuntime` together with its largest buffers could fail on a fragmented heap; keeping `br_engine_t` (12,864 B) static cost RAM even when Soft-BR never started.
- **What was done**: (1) `CONFIG_SOFTBR_A2DP_SINK=n` sets `SOFTBR_WITH_SINK=0` (`br_ll/softbr_features.h`; `BTC_SINK` up to 0.2.0), making `local_is_sink()` (`btc_l2cap_avdtp.cpp`) and `is_sink()` (`btc_host.cpp`) compile-time `false` (`always_inline`) so the compiler strips sink protocol code and SDP records, while the linker drops uncalled sink runtime, decoder, and I2S code. (2) A sink skips allocating `pcm_ring` (32 KB), `media_q` (16 KB, moved out of `BtcRuntime`), the encoder, and the stream task (12 KB stack), spending 47 KB jitter buffer + 4.2 KB decoder/parser/state + 4 KB output stack + 3.8 KB I2S (or 8 KB USB) instead. (3) `BtcRuntime`, `rx_buf` (16 KB at default `BTC_RX_RING_BYTES`), `pcm_ring` (32 KB), and `media_q` (16 KB) are allocated in separate `runtime_calloc()` calls to fit fragmented heaps. (4) `softbr_port_rw.c` allocates `br_engine_t` (12,864 B) on heap in `softbr_port_start()` rather than static BSS. (5) Since 0.3 every part that an application can do without has a switch of its own (`SOFTBR_WITH_...` in `br_ll/softbr_features.h`, the menu "Features"): 0 takes the code out at compile time, in the state machines too, not only the functions that nobody calls.
- **Effect**: `CONFIG_SOFTBR_A2DP_SINK=n` saves about 5 KB of flash in the protocol layer, plus about 36 KB dropped automatically by the linker when sink APIs are not called. Moving `media_q` out of `BtcRuntime` saves a sink 16 KB (60 KB total skipped source buffers/stack). Example `a2dp_tone` images: C3 489 KB, S3 479 KB, C6 594 KB (0.2.0). On the C3 a program with everything that is on by default takes 734,096 B and one with the least 499,520 B; the table in `components/softbr_a2dp/docs/options.md` "Features" has each switch by itself.
- **Evidence**: **hardware measured** (final ESP-IDF v5.5.5 builds); `components/softbr_a2dp/docs/options.md`; `components/softbr_a2dp/test/features` links any selection, `test/check_features.py` finds a switch that is read before it is set.
- **Where**: `components/softbr_a2dp/Kconfig`, `components/softbr_a2dp/CMakeLists.txt`, `components/softbr_a2dp/third_party/softbr/br_ll/softbr_features.h`, `components/softbr_a2dp/third_party/softbr/p4_bt_classic/src/btc_l2cap_avdtp.cpp` `BTC_SINK`, `local_is_sink()`, `components/softbr_a2dp/third_party/softbr/p4_bt_classic/src/btc_host.cpp` `BtcRuntime`, `is_sink()`, `runtime_calloc()`, `bt_classic_init()`, `components/softbr_a2dp/port/rwbt/softbr_port_rw.c` `s_eng_mem`, `softbr_port_start()`
- **Status**: in use

### 42. Spec worst-case buffer sizing rules and low-RAM build overrides
- **Chips**: all
- **Cost before**: Sizing protocol and audio buffers from observed peaks risks truncation or overflow on spec-legal maximum frames or bursts, while fixed large queue depths exceed the free internal heap of constrained ESP32-C3 applications.
- **What was done**: Every fixed buffer is sized from specification worst cases with zero dynamic heap inside `br_ll`, `sbc_dec`, `btc_media_rx`, and `sink_jbuf`:
  - `kRxItemMax = max(1 + 4 + 4 + BTC_L2CAP_LOCAL_MTU, 1 + 2 + 255) = 677 B` (full L2CAP MTU or 255-byte HCI event); `BTC_L2CAP_LOCAL_MTU = 668 B` fits `BR_ACL_SDU_MAX = 672 B` (4 B L2CAP header + 668 B); `BR_ACL_RX_REASM_MAX = 1024 B`;
  - `BTC_MEDIA_RX_FRAME_MAX = SBC_DECODER_MAX_FRAME_BYTES = 524 B` (dual channel, 8 subbands, 16 blocks, bitpool 128); `btc_media_rx_t` is 568 B on 32-bit chips; `sbc_decoder_t` is 1,640 B;
  - `SINK_JBUF_PACKET_MAX = 15 * 128 = 1920` frames (A2DP 1.3 4-bit frame count max 15 x 128 samples/frame); `sink_jbuf_capacity()` reserves `target_ms + SINK_JBUF_BAND_MS (20 ms) + 2 * SINK_JBUF_PACKET_MAX + LOOKAHEAD (2)`;
  - `BR_FAST_BODY_MAX = BR_KS_BYTES = 192 B` (2 B payload header + 183 B max DH3 + 2 B CRC, rounded up); `BR_RX_LEN_1SLOT = 40 B`, `BR_RX_LEN_3SLOT = 197 B`; `BTC_MEDIA_PKT_MAX = 512 B` (3 x 168 B DH3 minus 17 B headers).
  For RAM-constrained builds, compile-time macros scale queue depths and stacks safely (`BTC_RX_RING_BYTES` 16384 -> 2048 or 10240 with sink/voice guarded by `static_assert >= 2 * (kRxItemMax + 2)`, `BTC_PCM_RING_FRAMES` 8192 -> 3328 guarded by `static_assert >= kPcmTargetFrames + 1024`, `BTC_MEDIA_QUEUE_DEPTH` 32 -> 12, `BTC_LMP_TRACE`/`BTC_UPPER_TRACE` 64 -> 4, `BTC_MAX_SCAN_DEVICES` 24 -> 8, `SOFTBR_C3_EVT_Q_LEN` 16 -> 10, and stack macros). They have a menu ("Memory": standard, low, or each size by itself) and one header, `br_ll/softbr_memory.h`, with the reason and the lower limit of each.
- **Effect**: Zero heap churn in core link-layer and sink DSP modules; documented low-RAM configuration cuts host queues and rings substantially for constrained C3 apps (exact total RAM saving depends on chosen overrides).
- **Evidence**: **static analysis only** (compile-time formulas and `static_assert` checks) and **hardware measured** (all default runs); `components/softbr_a2dp/docs/options.md`.
- **Where**: `components/softbr_a2dp/third_party/softbr/p4_bt_classic/src/btc_host.cpp` `kRxItemMax`, `BTC_RX_RING_BYTES`, `BTC_PCM_RING_FRAMES`, `BTC_MAX_SCAN_DEVICES`, `BTC_EVT_STACK`, `BTC_SBC_STACK`, `components/softbr_a2dp/third_party/softbr/p4_bt_classic/src/btc_rx_ring.h` `btc_rx_ring_t`, `components/softbr_a2dp/third_party/softbr/p4_bt_classic/src/btc_l2cap_avdtp.h` `BTC_L2CAP_LOCAL_MTU`, `components/softbr_a2dp/third_party/softbr/p4_bt_classic/src/btc_media_rx.h` `BTC_MEDIA_RX_FRAME_MAX`, `components/softbr_a2dp/src/sbc_dec.h` `SBC_DECODER_MAX_FRAME_BYTES`, `SBC_DECODER_MAX_FRAME_SAMPLES`, `sbc_decoder_t`, `components/softbr_a2dp/src/sink_jbuf.h` `SINK_JBUF_PACKET_MAX`, `SINK_JBUF_SLEW`, `SINK_JBUF_BAND_MS`, `SINK_JBUF_DEADBAND_MS`, `SINK_JBUF_AVG_MS`, `SINK_JBUF_FADE`, `SINK_JBUF_PPM_MAX`, `sink_jbuf_capacity()`, `components/softbr_a2dp/src/sink_jbuf.c` `sink_jbuf_capacity()`, `components/softbr_a2dp/third_party/softbr/br_ll/br_engine.h` `BR_MAX_INQ_CACHE`, `BR_LMP_TX_QUEUE`, `BR_ACL_TX_CREDITS`, `BR_ACL_SDU_MAX`, `BR_ACL_RX_REASM_MAX`, `components/softbr_a2dp/third_party/softbr/br_ll/br_engine_int.h` `BR_KS_BYTES`, `BR_RX_LEN_1SLOT`, `BR_RX_LEN_3SLOT`, `components/softbr_a2dp/third_party/softbr/br_ll/br_fast.h` `BR_FAST_BODY_MAX`, `components/softbr_a2dp/third_party/softbr/p4_bt_classic/src/btc_media_queue.h` `BTC_MEDIA_QUEUE_DEPTH`, `BTC_MEDIA_PKT_MAX`
- **Status**: in use

### 43. RAM-cached asynchronous NVS bond store
- **Chips**: all
- **Cost before**: Direct NVS flash erases and writes disable flash cache and stall real-time radio and audio threads.
- **What was done**: `kv_cache.c` serves all `bt_classic_kv_t` `get`/`set`/`erase` calls directly from a 4-slot RAM cache under a spinlock, tracking per-slot generations. A low-priority background task (`sbr_store`, priority 2 in `sbr_store.c`) flushes dirty slots to NVS outside the lock. See hardware-hacks.md #59 "RAM-cached asynchronous NVS bond store".
- **Effect**: Removes synchronous flash-write latency from the host and radio paths; hardware verified across reboots on C6, C3, and S3 (2026-12-09). Exact stall time avoided is not measured.
- **Evidence**: **hardware measured**; `docs/hardware-hacks.md` #59.
- **Where**: `components/softbr_a2dp/src/kv_cache.c` `kv_cache_init()`, `kv_cache_set()`, `kv_cache_get()`, `kv_cache_erase()`, `kv_cache_flushed()`, `kv_cache_next_dirty()`, `components/softbr_a2dp/src/sbr_store.c` `sbr_store_init()`, `sbr_store_sync()`, `sbr_store_kv()`, `flush_task()`
- **Status**: in use

### 44. Performance compiler flags and full CPU frequency
- **Chips**: all
- **Cost before**: Default size optimisation (`-Os`) slows SBC encoding and software link-layer bit work, and upstream measurements (`components/softbr_a2dp/docs/measurements.md`) found CPU light sleep shifted `esp_timer` about 3% fast, making 6 to 18% of SDUs arrive late.
- **What was done**: Example `sdkconfig.defaults*` files set `CONFIG_COMPILER_OPTIMIZATION_PERF=y` and run the CPU at full clock (`CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ_160=y` on C3 and C6, `CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ_240=y` on S3) without power management (`CONFIG_PM_ENABLE` unset).
- **Effect**: Used in all hardware streaming runs; isolated speedup over `-Os` is not measured in the sources.
- **Evidence**: **hardware measured** (active on all hardware builds; upstream light-sleep study in `components/softbr_a2dp/docs/measurements.md`); `components/softbr_a2dp/docs/integration.md`.
- **Where**: `examples/a2dp_tone/sdkconfig.defaults`, `examples/a2dp_tone/sdkconfig.defaults.esp32c3`, `examples/a2dp_tone/sdkconfig.defaults.esp32c6`, `examples/a2dp_tone/sdkconfig.defaults.esp32s3`, `components/softbr_a2dp/docs/measurements.md`
- **Status**: in use (example defaults)

---

## Test tooling

### 45. Targeted -O2 and unsanitised builds for long host tests and LAP sweeps
- **Chips**: all (host test suite)
- **Cost before**: Running two simulated hours of jitter-buffer drift tests (`test_sink_jbuf.c`) or iterating over all 2^24 (16,777,216) Bluetooth LAPs (`host/lap_share.c`) at `-O1` with ASan/UBSan makes host runs slow.
- **What was done**: `components/softbr_a2dp/test/sink/run.sh` overrides the default `-O1` with `-O2` for `test_sink_jbuf.c` (keeping ASan/UBSan), and `host/Makefile` compiles `lap_share` with `-O2` and without sanitisers (unlike `BR_CFLAGS`, which uses `-O1` plus ASan/UBSan).
- **Effect**: Enables routine execution of two-hour drift simulations and full 2^24 LAP sweeps; exact wall-clock speedup not measured.
- **Evidence**: **simulator only**.
- **Where**: `components/softbr_a2dp/test/sink/run.sh`, `host/Makefile`, `host/lap_share.c` `main()`
- **Status**: in use

### 46. Single 5-smooth FFT channeliser and cached GFSK templates in br_sniff
- **Chips**: all (host SDR analysis tool)
- **Cost before**: Demodulating up to 15 whole 1 MHz channels per 16,380-sample ESP-SDR capture in the time domain, or rebuilding the Gaussian pulse and 128-entry 5-symbol GFSK template matrix for every burst, multiplies host analysis cost.
- **What was done**: `tools/brsniff/demod.py` pads each capture to a 5-smooth microsecond span (multiples of 15 with prime factors 2, 3, and 5 via `capture_span()`), computes one FFT per capture (`spectrum()`), and slices out every 1 MHz channel in the frequency domain at a uniform 8 MS/s (`SPS = 8`). `pulse()` (`@lru_cache(maxsize=1)`) and `templates(round(h, 2))` (`@lru_cache(maxsize=64)`) cache the Gaussian pulse and conjugate template bank across bursts.
- **Effect**: Full Python unit suite (`tools/test_br_sniff.py`) completes in about 10 s, and the 2,880-capture SNR sweep (`rates 60`) completes in about 2 minutes.
- **Evidence**: **simulator only** (benchmark of synthetic captures in `docs/br-sniff.md`).
- **Where**: `tools/brsniff/demod.py` `capture_span()`, `spectrum()`, `channel()`, `pulse()`, `templates()`, `docs/br-sniff.md`
- **Status**: in use

### 47. Dense-link AFH test mode (A2DP_TONE_DENSE) for narrow-band SDR captures
- **Chips**: all (bench build option)
- **Cost before**: With 79-channel hopping and 24-slot idle POLL intervals, 1 ms / 15 MHz ESP-SDR burst captures rarely contained both a central packet and its peripheral reply on air.
- **What was done**: Building `examples/a2dp_tone` with `-DA2DP_TONE_DENSE=1` sends vendor commands (`BR_VS_SET_KNOBS` and `BR_VS_SET_AFH`) on link configuration to set `poll_interval_slots = 4` and restrict AFH to 20 contiguous channels (2432..2451 MHz), keeping both halves of each exchange on one frequency inside the sniffer's view.
- **Effect**: Allowed ESP-SDR captures to observe 72 and 136 complete on-air exchanges cleanly, calibrating `BR_STAMP_US` from 40 to 43 (+3.10 us -> +0.28 us, sd 0.74 us).
- **Evidence**: **hardware measured**; `docs/peripheral-role.md` ("On the ESP32-C6").
- **Where**: `examples/a2dp_tone/main/main.c` `A2DP_TONE_DENSE`, `dense_link()`, `on_event()`
- **Status**: off by default (bench build flag)

### 48. Stage-focused simulator shortcuts and scaled E0 cross-checks
- **Chips**: all (host test suite)
- **Cost before**: Sweeping dozens of speaker clock seeds across full inquiry + paging + streaming runs, or running 5,000 Python bit-serial E0 vectors on every `make test`, would make routine host regression slow.
- **What was done**: `host/sim_c3.c` supports `--stage3-only` (keeps baseline fast radio model during inquiry so only paging/streaming tests the degraded C3 model), `--page-only` (exits immediately after Connection Complete for `host/page_stats.sh` 39-seed sweeps), and `--stream-only` (applies the tested radio model only after encryption). `host/Makefile` runs clock-wrap checks with `--stream 100` (`sim_duplex`) and scales `make e0` to 500 random cases against `host/e0_ref.py` (after the one-off 5,000-case verification).
- **Effect**: Enables multi-seed sweeps (`make sweep`, `make paging`) and routine `make test` runs; exact wall-clock savings not measured.
- **Evidence**: **simulator only** (stage-focused `sim_c3` flags added in an earlier version of the code).
- **Where**: `host/sim_c3.c` `main()`, `host/page_stats.sh`, `host/Makefile`
- **Status**: in use

---

## Voice

### 49. The ACL's turn before the next voice instance (br_sco_fill_after_acl)
- **Chips**: all; most for C3/S3 (2 radio pairs)
- **Cost before**: With the voice slots queued about one instance ahead, a 2-pair radio was full of voice items and
  the ACL got one pair per instance: 51 kbit/s each way next to HV3 in `sim_duplex`.
- **What was done**: The next instance waits while the ACL's slot before it can still be reached and the ACL has
  something to do; it is queued right after the ACL pair (`docs/hardware-hacks.md` 84). The time order of the
  C3/S3 ring is kept. The slot looked at is the one the ACL goes in: the second free one with the test
  `BR_SCO_FLAG_ACL_SECOND` (fix-voice; the first was looked at, no change seen in `sim_duplex --acl-second`).
- **Effect**: 98 to 104 kbit/s each way at once next to HV3 or EV3 with a 4-item central; the same with 8 items and
  an eSCO window.
- **Evidence**: **simulator only** (`sim_duplex --voice`, 40 seeded runs).
- **Where**: `br_ll/br_sco.c` (`central_fill`, `periph_fill`, `br_sco_fill_after_acl`), `br_ll/br_engine.c`
  (`br_i_schedule_next_step`), `br_ll/br_slave.c` (`br_slave_step`)
- **Status**: in use

### 50. Voice packets decoded in the radio interrupt with both answers built beforehand (peripheral)
- **Chips**: C6 (the peripheral), the simulator
- **Cost before**: The peripheral's voice packet goes 625 us after the central's starts, and in a window it has to
  be a NULL when the central acknowledged ours; the engine task cannot decide that in time.
- **What was done**: `periph_queue` builds both answers (the voice packet and a NULL, whitened and ciphered) with the
  RX item; `br_sco_peek` and `br_sco_pick_reply` (radio interrupt, `BR_ISR_CODE`) check the header with `br_fast` and
  pick one, as for ACL (entries 1 and 2). The voice payload is decoded later in the task.
- **Effect**: an answer in every instance the central's packet is heard; simulator only so far.
- **Evidence**: **simulator only**.
- **Where**: `br_ll/br_sco.c` (`periph_queue`, `br_sco_peek`, `br_sco_pick_reply`), `br_ll/br_slave.c`
  (`br_engine_peek`, `br_engine_pick_reply`)
- **Status**: in use

### 51. Concealment pitch search at 16 kHz on every other lag, then the best one's neighbours
- **Chips**: all (the voice receiver, mSBC)
- **Cost before**: The pitch period of a lost mSBC frame is looked for over lags of 2.5 to 15 ms with a 2.5 ms
  window: 201 lags of 40 multiply-adds (and 40 for the energy) at 16 kHz, about 16 k multiply-adds at the start of
  every loss, in the task that also decodes.
- **What was done**: At 16 kHz only every other lag is tried, then the two next to the best. A voiced period spans
  many samples at 16 kHz, so the normalised correlation does not change much from one lag to the next.
- **Effect**: half the search (103 lags instead of 201); the mSBC concealment numbers in `docs/voice.md` (34.9 to
  48.8 dB for tones with 1 or 5 % loss) are with it.
- **Evidence**: host test (`test_voice_audio.c`).
- **Where**: `src/voice_audio.c` (`plc_period`)
- **Status**: in use

### 52. CVSD in 32 bits, the decimator's symmetric taps folded
- **Chips**: all (the voice codec); most for C3 and C6 (32-bit cores without 64-bit multiplies)
- **Cost before**: The CVSD filters are 289 taps at 64 kHz. The interpolator summed in 64 bits, the decimator
  multiplied Q15 taps by y in Q16 (a 64-bit product and sum, 12 instructions a tap on the C6), and the loop's two
  leaks were 64-bit products. On the C6 as an Audio Gateway with SCO the audio task then took the whole CPU: the task
  watchdog fired 5 s after the audio started and the link was lost (supervision timeout).
- **What was done**: The interpolator sums in 32 bits (a phase's taps sum to under 18 300 in magnitude: exact), all
  eight phases in one pass over the history with the eight sums in registers (as an array GCC kept them in memory:
  9 instructions a tap, now 3.5). The decimator keeps y / 8 (13 bits; the error after the filter is near
  -90 dBFS, far under CVSD's noise) twice in a row, so that the newest 289 are contiguous, and adds the two samples
  of each pair of equal taps before the multiply: 145 multiplies an output instead of 289, all in 32 bits. The leaks
  (31/32 and 1023/1024, rounded half away from zero) are a - (a + den/2 - 1) / den in 32 bits, exact, and the
  loop's state is held in locals for a call (stores to the history would make GCC store it after every bit). The step
  grows when the last max(J, K) bits are equal, which is what the J and K tests together are. The encoder's bits are
  those of the 64-bit form; the decoder's PCM is within 4 of it.
- **Effect**: a packet each way (30 samples, due every 3.75 ms) takes 0.73 ms on the C6 and 0.80 ms on the C3 at
  least; 1.49 and 1.34 ms in 32 bits with the sums in memory; the 64-bit form overloaded the C6 within 5 s. In
  5-minute calls the codecs take 23 to 29 % of the C6 and 23 % of the C3, and the idle task keeps 28 to 32 %
  (`docs/voice.md`, Hardware).
- **Evidence**: **hardware measured** (2026-12-19) and host test `test/voice/test_cvsd_ref.c` (the 64-bit form kept
  as the reference: equal bits, PCM within 4, RMS under 0.9, over tones, noise, full-scale squares and a sweep);
  `test_voice_codec.c` and `test_voice_audio.c` SNRs within 0.1 dB of before.
- **Where**: `src/voice_codec.c` (`cvsd_step`, `cvsd_encode_order`, `cvsd_decim_out`, `cvsd_decode_order`),
  `src/voice_codec.h` (`cvsd_dec_t`)
- **Status**: in use

### 53. The voice audio task drops what it is too late for and never takes the whole chip
- **Chips**: all (most for C3 and C6, whose radio work shares the one core)
- **Cost before**: The audio task (priority 12) decoded every packet waiting. When the codec, the application, the
  radio and the host needed more than the chip had, it never blocked: the tasks below it (the host's event task,
  the C6's transport to the host at priority 2, the idle task) stopped, and with them LMP and the link.
- **What was done**: With more than 6 packets (22.5 ms) waiting, all but the newest are dropped unplayed (counted,
  `rx_late`; the controller sends its idle byte for what is not sent back). After 10 ms of work without blocking the
  task sleeps a tick, so that the tasks below always run (dropping alone was not enough: a task that only just keeps
  up never blocks either). The time spent in the codecs is counted (`codec_us`, and the least for a packet each way
  of the last 256, `codec_min_us`); `examples/voice_bench` prints both with the idle task's share.
- **Effect**: an overloaded chip plays with gaps instead of losing the link. In the calls of entry 52 only packets
  at the start are dropped (6 to 15, while the link starts). With the speaker callback spinning 3 ms of every
  3.75 ms (`VOICE_BENCH_BURN_US=3000`, C6 Audio Gateway, CVSD over eSCO): with the drops alone the task watchdog
  fired 5 s into the audio; with the 10 ms rule the link and the call stayed up for the 90 s run, the idle task kept
  2 %, and a fifth of the packets were dropped (the audio both ways broken, as it has to be).
- **Evidence**: **hardware measured** (2026-12-19).
- **Where**: `src/softbr_voice.c` (`audio_task`, `send_one`, `BACKLOG_MAX`, `BUSY_MAX_US`), `include/softbr_voice.h`
  (`rx_late`, `codec_us`, `codec_min_us`), `examples/voice_bench/main/main.c` (`status_line`, `VOICE_BENCH_BURN_US`)
- **Status**: in use

### 54. The central's voice pairs as the hop map's channel statistics
- **Chips**: all (the central)
- **Cost before**: The adaptive hop map (`btc_afh.h`) judges channels from the pairs the controller counted per channel
  in a 10 s window; only ACL pairs counted, and next to a call the ACL has few (a C3/S3 central polls once in 128
  instances while idle), so no window during a call had enough pairs to judge.
- **What was done**: Each voice pair of the central (its packet and the peer's answer in the reserved slots) counts on
  its channel as an ACL pair does (`br_i_chan_count`, from `central_rx`), and the voice host reads the window every
  10 s (`docs/hardware-hacks.md` 91).
- **Effect**: about 2 670 pairs in a 10 s window at Tsco 6, some 34 a channel over 79: past `BTC_AFH_MIN_TRIED` (6) on
  every channel, at no air time.
- **Evidence**: **simulator only** for the counts (`sim_duplex`); the map changes themselves ran on hardware (`docs/hardware-hacks.md` 91).
- **Where**: `br_ll/br_engine.c` (`br_i_chan_count`), `br_ll/br_sco.c` (`central_rx`), `btc_host.cpp` (`voice_work`)
- **Status**: in use

### 55. C3/S3 central: half the voice cost of an instance given to the ACL
- **Chips**: C3, S3 (central)
- **Cost before**: An instance given to the ACL (`docs/hardware-hacks.md` 88) lost a packet each way: 0.8 % of
  instances while the ACL is idle, up to a quarter while it is busy.
- **What was done**: Our packet goes out alone in the instance's reserved slot (no reception after it, so the ACL pair
  may still start two slots later); only the peer's packet is lost (`docs/hardware-hacks.md` 93).
- **Effect**: the peripheral gets every packet of the central that the air lets through: in `sim_duplex --c3` with
  L2CAP frames both ways its good share went from about 76 % to 97 %; on hardware the C6 peripheral from 99.2 % to
  99.99 % in 5-minute calls (mSBC tone 73.5 to 74.5 dB instead of 47 to 51), 99.96 % with an echo load that took one
  instance in 6.
- **Evidence**: **simulator** and **hardware measured** (`docs/voice.md`, Hardware).
- **Where**: `br_ll/br_sco.c` (`central_queue_tx_only`, `central_yield`)
- **Status**: in use

### 56. The CVSD loops and taps in RAM
- **Chips**: all (most for the C6)
- **Cost before**: The CVSD encoder and decoder (`cvsd_encode_order`, `cvsd_decode_order`, 289 taps each way) ran from
  flash through the cache, and their time moved with where the linker put them. On the C6 as an Audio Gateway with
  CVSD, the same code took 756 us for a packet each way at least in one build (2026-12-19's) and 1 174 us in the
  next (voice2, 2 KB further on), the codecs 30.4 and 32.3 % of the chip, the idle task 27.7 and 23.8 %.
- **What was done**: Both functions in IRAM and both tap tables in DRAM on the chips (`CVSD_HOT`, `CVSD_TAPS`; empty
  for the host tests).
- **Effect**: 673 us for a packet each way at least on the C6, the codecs 26 to 27 %, the idle task 28.5 % (90 s A/B
  runs of each build, C6 AG, CVSD over eSCO, the same C3 HF), for 1.3 KB of IRAM and 1.2 KB of DRAM. The C3, whose
  time had not moved with the layout (796 to 809 us in every build), went to 682 us, its codecs from 23.5 to 19.3 %
  and its idle task from 29.0 to 36.2 % (5-minute call v2-g3 against v2-f3, `docs/voice.md`).
- **Evidence**: **hardware measured** (2026-12-22).
- **Where**: `src/voice_codec.c`
- **Status**: in use

---

## C3 peripheral

### 57. C3/S3 answer queued from the central's header, its bytes written while it goes
- **Chips**: C3, S3 (run on the C3 only)
- **Cost before**: No answer at all: with the window still receiving until P + 493 (P + 1741 for 3-slot windows), a push
  220 us ahead and the length, channel and access address read 150 us ahead, an answer decided at the packet's end
  missed its slot by 50 to 100 us. The probes had pointed at a shorter pre-fetch, which the radio does not take.
- **What was done**: A timer looks into the receive buffer (8 us a byte); once the header is in, the answer item is
  pushed at priority 31 with a stand-in of the right slot, channel and length; the picked packet's bytes go over it when
  the packet is in, up to 30 us before the answer starts (`docs/hardware-hacks.md` 94).
- **Effect**: of the 106 932 packets of a C6 central that the C3 heard in 10 minutes of streaming, it answered all but one
  in their slot (106 812 of them 3-slot; run f1c1, the final code). The push is 230 us
  or more ahead in every case (no late push), the look takes at most 139 us and the pick 92 us of interrupt time (142
  and 94 in run m2, 139 and 92 in rc3).
- **Evidence**: **hardware measured** (`docs/peripheral-role.md` "The ESP32-C3 as peripheral").
- **Where**: `components/softbr_a2dp/port/rwbt/br_c3_radio.c` (`look_cb`, `rep_header`, `rep_final`)
- **Status**: in use

### 58. C3/S3 answers padded to the length byte: one length for every 1-slot answer
- **Chips**: C3, S3 (run on the C3 only)
- **Cost before**: With the sync word in the payload, each packet has its own length (a NULL 17 bytes, a DH1 47) and
  the item starts 60 us before the slot: the length is fixed at the pre-fetch, 210 us before the answer's slot, before
  the central's packet is in.
- **What was done**: The access address is the sync word's first 32 bits and the packet is padded to the modem's length
  byte there (`docs/hardware-hacks.md` 95), so NULL, data and next packet of a slot all have the same length and only
  bytes change; the item starts 4 us before the slot (56 us later). Centrals without a usable byte get the old framing,
  as long as the slot's longest packet.
- **Effect**: the pick has until 30 us before the answer instead of 165; it ran 94 us at most.
- **Evidence**: **hardware measured** (probe stage 3, the links of `docs/peripheral-role.md`).
- **Where**: `components/softbr_a2dp/port/rwbt/br_c3_radio.c` (`c3_tx_direct`, `rep_as_queued`)
- **Status**: in use

### 59. Peripheral: a listening grid that cannot settle on the central's unused slots
- **Chips**: all (engine); it changes something only on radios that cannot listen in the central slot after an empty
  window (the C3 and S3)
- **Cost before**: The C3 peripheral listens every second central slot at best, on a fixed half of the pairs while it
  hears nothing. A central on the other half (our C6 with work to do, the new connection's POLLs, idle POLLs every 24
  slots) was not heard for seconds: 1 134 empty windows in a row and six new connections lost in run ns1, links ended
  with 0x08 in runs m2 and rd4, 88 to 258 packets lost at the start of rc4 and m2, 1 558 in ns1 (bitpool down to 23).
- **What was done**: One central slot more at random after three empty windows in a row (one in a new connection)
  (`docs/hardware-hacks.md` 99).
- **Effect**: the first page made the link in ph3 and f1c1, the longest run of empty windows was 28 (f1c1), 60 % of the
  windows heard a packet (21 % in ns1, 55 % in m2) and the stream stayed at bitpool 34 with no packet lost; stepping after
  every empty window instead heard 38 % (ph1). Two later 600 s runs (i3, i4) lost a first link once and 41 packets in the
  first minute once, and ran at bitpool 28: better than before, not solved.
- **Evidence**: **hardware measured** (`docs/peripheral-role.md` "The listening grid and the review"), **simulator**
  (`sim_duplex --c3-periph`).
- **Where**: `components/softbr_a2dp/third_party/softbr/br_ll/br_slave.c` (`sl_link_arm`)
- **Status**: in use

### 64. Peripheral: the key streams of the next exchange, made while this one is on the air
- **Chips**: all (engine), measured on the C3
- **Cost before**: The peripheral built its answers right before the window they belong to. For a 3-slot answer on an
  encrypted link that took the C3 1.5 ms, two thirds of it the E0 key streams of the window and of the answer: on top of the
  arbiter's lead that is past the central's next slot, and the C3 heard every second packet.
- **What was done**: Once a window is queued, the engine makes the key streams of the one that will most likely follow: as
  far away as the last one was, with separate distances after a packet and after an empty window (`sl_ks_ahead`). A
  key stream depends on the slot, not on the data, so a wrong guess costs the time and nothing else. The central has done
  the same since its first version; the buffers are the same.
- **Effect**: 0.9 to 1.0 ms to build instead of 1.5; with entries 111 to 113 of `docs/hardware-hacks.md` the C3 as a
  peripheral source went from bitpool 10 to 34 (C6 as the central and sink).
- **Evidence**: **hardware measured** (2026-12-25)
- **Where**: `components/softbr_a2dp/third_party/softbr/br_ll/br_slave.c` (`sl_ks_ahead`)
- **Status**: in use for answers while there is something to send, and for windows after 1-slot packets with a payload;
  entry 78 replaced the rest

### 66. C3 peripheral: windows planned 300 us ahead instead of 872
- **Chips**: C3, S3 (measured on the C3)
- **Cost before**: The ROM's scheduler wants 872 us of notice for a window, on top of the 0.5 to 1.1 ms in which the answers
  are built. The C3 missed the central's next packet whenever the sum was too long, and the central sent it again.
- **What was done**: Such a window goes straight into the ring that the scheduler feeds, which needs 230 us
  (`docs/hardware-hacks.md` 114), and the engine learns in which slot the central sends (113).
- **Effect**: C6 source to C3 sink: bitpool 28 to 42 for whole runs instead of falling to 10 to 20 within seconds.
- **Evidence**: **hardware measured** (2026-12-25), **simulator** (`sim_duplex --paced --p-window`)
- **Where**: `components/softbr_a2dp/port/rwbt/br_c3_radio.c` (`c3_sched_rx_reply`)
- **Status**: in use

### 80. C3 peripheral: the next slot at once after a refused window
- **Chips**: C3, S3 (measured on the C3)
- **Cost before**: The C3 refuses a window that begins right after its own answer (`docs/hardware-hacks.md` 112). The
  engine then waited two slots and opened the next window 8 slots after the central's last packet. A C6 as the central
  sends 6 slots after it, so that packet was missed and came again. The faster the C3 built its answers, the more often it
  asked for the refused window: entry 78 alone made the bitrate from a C6 fall from bitpool 37 to 26 or 31 in 3 of about 10
  runs.
- **What was done**: After a refusal the engine tries the following slot at once, and waits two slots only if that one is
  refused too.
- **Effect**: a C6 streams to a C3 at bitpool 46 (289 kbit/s) in all 16 measured starts, where the version before ran at 37
  (240 kbit/s). No packet was lost. With the low memory setting it stays at 37. In the simulator with 5 % loss and answers
  built in 280 us, the mean delay of a frame fell from 122.8 to 17.8 ms.
- **Evidence**: **hardware measured** (2026-12-29), **simulator** (`sim_duplex --p-gap`; the engine without the change
  fails it)
- **Where**: `components/softbr_a2dp/third_party/softbr/br_ll/br_slave.c` (`sl_link_arm`, `refused`)
- **Status**: in use

## Ideas not yet done

Items explicitly recorded in the sources as open, untested, or future work:

- **Short 14-byte RX after central 3-slot packets**: Listening for only header + ARQN (14 bytes) after a central DH3 could double central DH3 cadence to every 2.5 ms (557 kbit/s in the NSDI 2026 BBC paper vs 3.75 to 5 ms here; `docs/related-work.md` item 1). Hardware probes P13 (C6) and P8 (C3) showed hardware length caps drop rather than truncate packets, so this would require cutting reception early (for example via C6 timeline restart) rather than `ls[2]`/`RXMAXBUF`.
- **Enabling `allow_short` on C6's speculative FHS ACK window**: Would recover the ~160 page IDs/s currently refused by the C6 scheduler due to `BR_RX_MIN_US = 500 us`, raising C6 paging from 480 to ~640+ IDs/s, subject to the short-gap TX drop risk in hardware-hacks.md #15 (`docs/peripheral-role.md`).
- **Per-TX Classic modulation trim (`h ~ 0.33`) from the C6 link-time hook and headset PER A/B tests**: Applying `0x600A200C[11:8]` and `0x600A20EC[31:24]` at TX insert still leaves some packets at `h ~ 0.49`; moving the write into the link-time hook, finding an equivalent register pair on C3, and measuring headset PER at 1, 5, and 10 m remain open (`docs/hardware-hacks.md` #9; `docs/related-work.md` item 2).
- **Re-testing 3 and 4 radio pool pairs on C3/S3 hardware**: Simulation shows `--pipe 3` substantially improves default-policy R1 paging (`20/38 -> 37/38` at 1,587 us lead), but 3 and 4 pairs have not been re-tested on hardware since the re-abort and prefetch-gap fixes (`components/softbr_a2dp/Kconfig`; `docs/stage3-paging.md`).
- **Hardware testing of host-tested features and optional flags**: `fast_pick` (M3), `spec_adaptive` (not enabled in `softbr_port_rw.c`), adaptive AFH (`btc_afh.h`), 32 kHz streaming with `btc_lowpass.h`, stored-SBC transcoding (`sbc_transcode_frame`), `SBC_ENC_IN_IRAM=1`, and fewer than 6 `CONFIG_BT_LE_MAX_CONNECTIONS` on C6 (`docs/status.md`; `docs/hardware-hacks.md` #56).
- **ESP32-S3 hardware run of 3-slot central RX and of the peripheral role**: S3 shares `port/rwbt` and builds cleanly, but 3-slot central RX and the peripheral role (entries 57, 58) have only been run on C3.
- **Real phone/computer centrals into the C6 peripheral and remaining 4.56% of LAPs**: Offset selection and the receive cut have been tested on hardware with a synthetic foreign LAP on a C3 central, not yet with a commercial phone or computer. Of all LAPs, 4.56% lack a 3-slot offset and remain at 1-slot, and the 18% of long offsets that break BLE access-address rules have not been individually probed on air (`docs/peripheral-role.md`).
- **Restarting the C6 timeline after central overrun `r_ble_phy_disable()`**: Implemented for the peripheral role (`reply_service`) after probe P12, still open in central `collect_rx_slot()` (`docs/hardware-hacks.md` #28).
- **Direct nRF52-style fixed-length RX on C6**: Blocked on reproducing the PHY test library's synthesizer/clock setup (`xtal_freq_rx_cal`, `phy_set_clk_conf(2)`, `rfpll_cal_track_set`) without disturbing the controller; not pursued further (`docs/peripheral-role.md`; `docs/re/c6-slave-timing.md`).
