# What has been tested

## By chip

| Chip | Radio path | On hardware |
|---|---|---|
| ESP32-C3 | RivieraWaves controller in ROM, items through its arbiter (`components/softbr_a2dp/port/rwbt`) | streams both ways with an ESP32-C6; an earlier version also played on commercial headphones (2026-12-09) |
| ESP32-S3 | same controller and port as the C3 | an earlier version played on commercial headphones (2026-12-09); this version is built, not run |
| ESP32-C6 | stock `libble_app.a` with one symbol hooked at link time (`components/softbr_a2dp/port/esp32c6`) | streams both ways with an ESP32-C3; an earlier version also played on commercial headphones (2026-12-05) |

## Headphones, tried by hand

Phones, computers, headsets and speakers are named here once somebody has tried them by hand with version 0.2.0 or
later.

| Device | Board and role | Version, date | Result |
|---|---|---|---|
| Baseus Bass BH1 Lite (headphones) | ESP32-C3, source | 0.2.0, 2026-12-23 | 44.1 kHz stereo, tracks of 45 s and 24 s, no packet lost, bitpool 28 |
| Baseus Bass BH1 Lite (headphones) | ESP32-C6, source | 0.2.0, 2026-12-23 | 44.1 kHz stereo, tracks of 24 s and 46 s; crackles in the first 15 s (162 packets lost) while the bitpool came down from 35 to 16, clean after that |
| Baseus Bass BH1 Lite (headphones) | ESP32-C3, source, AAC | before 0.3.0, 2026-12-24 | AAC-LC 96 kbit/s, 44.1 kHz stereo, a track of 45 s: no frame lost, one short dropout heard |
| Baseus Bass BH1 Lite (headphones) | ESP32-C3, source, [web player](../web) | after 0.3.0, 2026-12-28 | played from Firefox on macOS, sounds good; no figures taken |

Both boards reconnected from a saved pairing.

## Headphones, earlier versions

Tested on 2026-12-05 and 2026-12-09 with one pair of commercial Classic headphones, on versions before 0.2.0:

- **ESP32-C6**: streams. Paired with the headphones, played the example tone at 44.1 kHz SBC (bitpool
  adapting 17..34, 76 000+ packets in one run, no drops after the first seconds), and after a reboot reconnected from
  the bond saved in NVS without scanning. Pipelines up to 4 TX/RX pairs (about 640 page IDs/s sent, 0 baseband errors).
  Builds with ESP-IDF v5.5.5, 0 warnings, the controller hook verifies on the linked ELF.
- **ESP32-C3**: streams (2026-12-09). It paged and paired the same headphones, reconnected from the
  saved bond after reboots, and played a 30 s 44.1 kHz file from `tools/play_wav.py` in real time (bitpool adapting
  35 to 20, 30 media packets dropped in the first 10 s and none after, 0 underruns). Radio items run through the
  controller's arbiter with `CONFIG_SOFTBR_RW_POOL_PAIRS=2`, 0 baseband errors. Its pages went unanswered until
  2026-12-09 because the controller's DTM TX format sends a hardware pattern instead of the packet; TX items now use
  the BLE connection format, which sends the buffer ([c3-baseband-re.md](c3-baseband-re.md) section 8).
- **ESP32-S3**: same controller and the same adapter as the C3 (all constants identical,
  [s3-rwbt-map.md](s3-rwbt-map.md)). Streams (2026-12-09): with the C3's TX fix an ESP32-S3 board paired with the
  headphones and played the same 30 s file in real time (bitpool 23, 3 of 1512 media packets dropped, 4 PCM underruns),
  `CONFIG_SOFTBR_RW_POOL_PAIRS=2`.

## Between two boards

An ESP32-C3 and an ESP32-C6, with the received sound checked over USB.

### Music

- ESP32-C3 source to ESP32-C6 sink: 10 minutes, 35 627 media packets, none dropped or lost, no buffer underrun, bitpool
  34 (231 kbit/s at L2CAP in 3-slot packets).
- ESP32-C6 source to ESP32-C3 sink, the C3 as the central: 5 minutes, none dropped or lost, no underrun, bitpool 28.
- Both again with a central address that is not one of ours (300 s each, no packet lost).
- ESP32-C6 source to ESP32-C3 sink, the C6 as the central, after 0.3.0 (2026-12-29): bitpool 46 (289 kbit/s) in all 16
  measured starts with the standard memory setting, and bitpool 37 (240 kbit/s) with the low one. No packet lost
  ([optimisations.md](optimisations.md), entry 80).

Secure Simple Pairing, bonds kept in NVS, reconnecting from the bond and the adaptive bitpool have run on hardware too.

### Voice

HFP calls with CVSD and mSBC, either chip as the gateway, 5 minutes each, with 99.2 % of the voice packets heard by the
C3
and 99.99 % by the C6 ([voice.md](voice.md)). As the peripheral, the C3 (and the S3, which shares its port) sends no
voice
yet.

### Peripheral role

A board needs this role to be found and connected to ([peripheral-role.md](peripheral-role.md)).

- **ESP32-C6**: takes 3-slot packets from about 95 % of the device addresses a central can have, holding the rest to
  1-slot packets.
- **ESP32-C3** (since 2026-12-22; the S3 shares the port: built, not run): an ESP32-C6 central paged it and streamed
  to it in 3-slot packets, 10 minutes at bitpool 34 from a clean start with the first page making the link, no packet
  lost and no underrun. Before a fix of its listening grid, the same row lost links in their first seconds and up to
  258 packets at the start of a stream. With the fix, the start is better but not yet reliable. Of two later
  10-minute runs, one lost its first link after 14 s (starting at bitpool 34 and ending at 28) and the other lost 41
  packets in its first minute (bitpool 28 throughout); neither lost a packet after that.
- **ESP32-C3 as a source that a device connects to**: bitpool 34 with no packet lost to a central that takes 3-slot
  packets, as the C6 does. The C3 listens to every second central slot (every fourth 625 us slot, 2.5 ms) at best, so
  with a central that takes 1-slot packets only it stays near 86 kbit/s (bitpool 10 with gaps, not supported).

### Role switch

Built in, off by default. It runs both ways in the simulator and between a C3 and a C6, and music goes on after it as
before, without a lost packet ([peripheral-role.md](peripheral-role.md), "Role switch", R8 to R13). It has not yet run
with
a device of another make.

## Not yet tested on hardware

- **Built and host-tested, not yet run on hardware**: the adaptive hop map that leaves Wi-Fi-blocked
  channels, and stored SBC played at a lower bitpool than it was made with.
- **Run from an ESP32-C3 to an ESP32-C6, but not to headphones**: 32 kHz streams (the 31-tap low-pass has no host test)
  and stored SBC.
- **Not tested by itself**: the fast slot pick (`fast_pick`) was on in the board runs above, as it is by default, but
  has
  no hardware benchmark of its own. The public SBC encoder API (`softbr_a2dp_sbc_encoder_*`) has only been built; the
  `sbc_enc.c` encoder behind it is host-tested.
- **Phones, computers and headsets**: no phone or computer has been tested as the source of the sink, or as the central
  of either the C6 or the C3 peripheral, and no commercial headset or phone has been in a call with a board yet.
- **ESP32-S3**: shares the C3 port; this version is built, not run.
- **I2S output of the sink**: it has run on the C6, but the sound has only been checked from the PCM sent over USB.
