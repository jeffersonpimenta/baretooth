# Architecture

`softbr_a2dp` runs Bluetooth Classic Basic Rate audio (A2DP 1.3 source and sink, AVRCP, HFP 1.8 and HSP 1.2 voice) on
one BLE-only Espressif chip: ESP32-C3, ESP32-S3 or ESP32-C6. The link layer, Classic host, codecs and application share
the same chip. There is no second chip, no SDIO transport and no LE Audio.

The Soft-BR engine, the Classic host and the ESP32-C6 adapter derive from
[esp32-p4-c6-le-audio](https://github.com/ernimen7/esp32-p4-c6-le-audio) v0.2.1 (MIT License). Local changes are listed
in [`UPSTREAM.txt`](../third_party/softbr/UPSTREAM.txt).

## Layers

| Layer | Path | Notes |
|---|---|---|
| Public API and role runtimes | `include/`, `src/` | A2DP source (`softbr_a2dp.h`, `softbr_a2dp.c`), A2DP sink (`softbr_a2dp_sink.h`, `softbr_a2dp_sink.c`, `sink_jbuf.c`, `sink_media.c`, `sink_usbpcm.c`, `sbc_dec.c`), voice (`softbr_voice.h`, `softbr_voice.c`, `voice_link.c`, `rfcomm.c`, `hfp.c`, `voice_codec.c`, `voice_audio.c`) and RAM-cached async NVS bond storage (`kv_cache.c`, `sbr_store.c`). |
| Classic host | `third_party/softbr/p4_bt_classic` | LMP (Secure Simple Pairing with P-192 or P-256, legacy PIN fallback, authentication, E0 or AES-CCM setup, AFH, SCO/eSCO negotiation), L2CAP, SDP, AVDTP 1.3 (source and sink), AVRCP, fixed-point integer SBC encoder (`SBC_ENC_FIXED=1`, `BTC_SINGLE_CHIP=1`), adaptive bitpool (`btc_rate.h`), adaptive hop map (`btc_afh.h`) and 32 kHz low-pass (`btc_lowpass.h`). |
| SBC decoder | `third_party/oi_sbc` | Vendored fixed-point Open Interface SBC decoder used by the A2DP sink and mSBC voice. |
| In-process HCI | `port/common/esp_hosted_cyberdeck.h`, `port/common/softbr_port.h` | Standard H4 packets (commands, events, ACL, synchronous `0x03` voice) plus vendor opcode `0xFC31` (LMP, encryption, AFH, SCO/eSCO, diagnostics), routed directly in memory inside one chip. |
| Soft-BR link layer | `third_party/softbr/br_ll` | Portable C Basic Rate engine (`br_engine.c`, `br_slave.c`, `br_sco.c`, `br_air.c`, `br_fast.c`, `br_crypto.c`, `br_aes.c`, `br_hop.c`, `br_proto.c`). Builds and decodes every air packet in software: access code, header with HEC, payload with CRC, whitening, E0 or AES-CCM encryption, AFH, ARQ, 1-slot and 3-slot ACL, HV3/EV3 voice, central and peripheral roles. |
| Radio ports | `port/esp32c6`, `port/rwbt` | Selected at CMake configure time from `IDF_TARGET` (`CMakeLists.txt`). |

## Radio ports

- **ESP32-C6 (`port/esp32c6`)**: runs on top of the stock ESP-IDF v5.5.5 BLE controller (`libble_app.a`). At configure
  time, `project_include.cmake` builds a copy of `libble_app.a` with one symbol (`r_ble_lll_sched_pop_executed_sch` in
  `ble_lll_sched.c.o`) weakened and aliased to `orig_r_ble_lll_sched_pop_executed_sch`; `port/esp32c6/cmake/verify_hooks.py`
  checks the linked ELF. Soft-BR (`third_party/softbr/c6/main/br_c6_core.c`, `br_c6_radio.c`) runs inside the
  controller's LL task, inserting raw 1 Msym/s GFSK items into the scheduler, with a radio-interrupt hook for peripheral
  replies. Non-Soft-BR HCI packets pass through VHCI. A crash fuse (`br_c6_crash.c`) disables Soft-BR until the next
  boot after two panics (`BR_CRASH_LIMIT = 2`) and clears the count after 180 s (`BR_CRASH_FORGIVE_SECS`) without a
  crash. `-Wl,--wrap=esp_panic_handler` records panic details and `shim/cis_c6_shim.c` keeps a 32-entry trace ring in
  RAM for a debugger. Details: [`port/esp32c6/PORT.md`](../port/esp32c6/PORT.md).
- **ESP32-C3 and ESP32-S3 (`port/rwbt`)**: targets the RivieraWaves BLE controller (`libbtdm_app.a` and ROM).
  `br_c3_radio.c` submits TX items (BLE connection format 2) and RX items (DTM RX test format 29) through the controller's
  arbiter using Exchange Memory control structures and ROM function tables, and counts baseband errors instead of
  asserting. It holds up to `CONFIG_SOFTBR_RW_POOL_PAIRS` (default 2, range 1..3) pairs in flight.
  `softbr_port_rw.c` runs the engine in a dedicated FreeRTOS task (`softbr_rw`) that drains an H2C queue and
  polls every 1 ms. Details:
  [`docs/c3-baseband-re.md`](../../../docs/c3-baseband-re.md) and
  [`docs/s3-rwbt-map.md`](../../../docs/s3-rwbt-map.md).

## Link layer, roles and audio

- **Basic Rate only**: 1 Msym/s GFSK, 1-slot and 3-slot packets (no EDR). The engine sends 3-slot packets (default cap
  168 B, `BR_DEFAULT_DH3_CAP`) and falls back to 1-slot packets after two confirming strikes (`BR_SIZE_STRIKES = 2`),
  retrying after 2 s (`BR_SIZE_HOLD_US`) and doubling up to 32 s (`BR_SIZE_HOLD_MAX_EXP = 4`).
- **Central and peripheral roles**: a board can open links outbound (central) or accept inquiry and page scans
  (peripheral, enabled with `*_set_scan`). Peripheral-role support, 3-slot reception and role switch (built in, off by
  default with `BTC_ROLE_SWITCH=0`) are documented per chip in
  [`docs/peripheral-role.md`](../../../docs/peripheral-role.md).
- **Source or sink until the board restarts**: the application selects A2DP source (`softbr_a2dp_init`) or A2DP sink
  (`softbr_a2dp_sink_init`); voice (`softbr_voice_init`) works alone or after either of them. Kconfig options
  `CONFIG_SOFTBR_A2DP_SINK` and `CONFIG_SOFTBR_VOICE` (`Kconfig`) exclude unused sink or voice code from the build.
- **Audio paths**:
  - **A2DP source**: `softbr_a2dp_write` resamples PCM into an internal ring (`BTC_PCM_RING_FRAMES`, default 8192
    frames); the encoder packs SBC frames into a host media queue (`BTC_MEDIA_QUEUE_DEPTH`, default 32 packets) with
    adaptive bitpool control (`btc_rate.h`).
  - **A2DP sink**: received media packets pass through the OI SBC decoder into a jitter buffer (`buffer_ms`, default
    150 ms) with linear-interpolation drift correction (`sink_jbuf.c`) and out to I2S, USB or a PCM callback.
  - **Voice**: HFP 1.8 and HSP 1.2 over RFCOMM, with CVSD (8 kHz) and mSBC (16 kHz) over SCO (HV3) and eSCO (EV3)
    ([`docs/voice.md`](../../../docs/voice.md)).
- **Coexistence and limits**: one Classic link at a time. Wi-Fi shares the 2.4 GHz radio through the controller's
  scheduler or arbiter, and `btc_afh.h` adapts the hop map every 10 s while streaming. Concurrent BLE use by the
  application is not supported because the library owns the BLE controller in `ESP_BT_MODE_BLE` (see
  [integration.md](integration.md) and [api.md](api.md)).
- **Upstream background**: upstream's original Soft-BR design notes and hardware trials on the ESP32-C6 are in
  [bt-classic-soft-br.md](https://github.com/ernimen7/esp32-p4-c6-le-audio/blob/v0.2.1/docs/bt-classic-soft-br.md)
  (in Polish, upstream v0.2.1).
