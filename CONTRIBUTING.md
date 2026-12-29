# Contributing to BareTooth

## Running the tests

[docs/testing.md](docs/testing.md) lists the tests that run on your computer, without a board. Please run them before you send
a change. The web page has its own tests ([docs/web-player.md](docs/web-player.md#test-it)).

Build the affected examples against ESP-IDF v5.5.5 with `examples/<name>/build.sh esp32c3|esp32s3|esp32c6`. Fix any
compiler warning in this repository's files. After an ESP32-C6 build, verify the controller hook with
`components/softbr_a2dp/port/esp32c6/cmake/verify_hooks.py` (see [PORT.md](components/softbr_a2dp/port/esp32c6/PORT.md)).

## Hardware test reports

Keep host-tested changes distinct from hardware-verified ones. When reporting a hardware run, include:

- chip and board (for example ESP32-C3, ESP32-S3 or ESP32-C6);
- peer device (make, model, and role);
- run duration;
- counters from status logs or `softbr_a2dp_diag_text` (packets sent or received, dropped or lost, underruns,
  bitpool, disconnect reasons). Replace real Bluetooth addresses with `AA:BB:CC:DD:EE:FF`.

## Buffer sizes and protocol limits

Size buffers, queues and frame limits from the worst case allowed by the relevant Bluetooth specification (Core,
A2DP, AVDTP, AVRCP, RFCOMM, HFP, SBC), not from what one peer happens to send. State the derivation in a comment
beside the constant.

## Changes to vendored code

Mark every modification inside `components/softbr_a2dp/third_party/softbr/` with a `Local change` comment and record
it in [`UPSTREAM.txt`](components/softbr_a2dp/third_party/softbr/UPSTREAM.txt). Note any change inside
`components/softbr_a2dp/third_party/oi_sbc/` in its [`README.md`](components/softbr_a2dp/third_party/oi_sbc/README.md).

## Licence

Contributions are accepted under the project's licence: GNU AGPL, version 3 or later ([LICENSE](LICENSE)), with the
additional permission in [ADDITIONAL-PERMISSION.md](ADDITIONAL-PERMISSION.md). By sending a change you license it that
way and confirm that you have the right to. Two exceptions: a change of fewer than ten lines in a file marked MIT is
under the MIT License, and a change in `components/softbr_a2dp/third_party/oi_sbc` (except its `shim/`) under the
Apache License 2.0. No Contributor License Agreement (CLA) is required.

Do not add GPL or AGPL code from other projects: its authors have not given the additional permission.

A new source file starts with these two lines (`#` instead of `/* */` where the language needs it):

```c
/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* Additional permission under AGPL section 7: see ADDITIONAL-PERMISSION.md */
```

A file marked MIT that gets a larger change (ten lines or more) becomes `AGPL-3.0-or-later AND MIT` and gets the second
line too.
