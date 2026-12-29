# softbr_a2dp

The library of [BareTooth](../../README.md), as an ESP-IDF component. It adds Bluetooth Classic audio to the ESP32-C3,
ESP32-S3 and ESP32-C6, whose radio is made for Bluetooth LE only.

- **Source**: play music to Bluetooth headphones and speakers (A2DP), with volume, buttons and track information (AVRCP).
- **Sink**: be a Bluetooth speaker, with the sound on an I2S DAC, over USB or in a callback of yours.
- **Voice**: be the headset or the phone's side of a call (HFP and HSP).

The board is a source or a sink until it restarts, and calls work with both. What has run on which chip is in
[docs/status.md](../../docs/status.md).

## Quick start

You need ESP-IDF v5.5.5, exactly that version. On an ESP32-C3 or S3, PlatformIO works too.

1. Add the component to your project's `main/idf_component.yml`:

   ```yaml
   dependencies:
     softbr_a2dp:
       git: https://github.com/pcider/baretooth.git
       path: components/softbr_a2dp
   ```

2. Copy the settings from [`examples/a2dp_tone`](../../examples/a2dp_tone): `sdkconfig.defaults` and the file for your chip.

3. Connect and play:

   ```c
   #include "softbr_a2dp.h"

   softbr_a2dp_config_t cfg = SOFTBR_A2DP_CONFIG_DEFAULT();
   cfg.device_name = "my speaker box";
   ESP_ERROR_CHECK(softbr_a2dp_init(&cfg));
   if (softbr_a2dp_connect_last() != ESP_OK) {
       softbr_a2dp_device_t found[8];
       int n = softbr_a2dp_scan(found, 8, 6000, true);
       for (int i = 0; i < n; i++) {
           if (found[i].is_audio_sink && softbr_a2dp_connect(&found[i]) == ESP_OK) {
               break;
           }
       }
   }
   softbr_a2dp_start();
   for (;;) {
       softbr_a2dp_write(pcm, frames, 44100, 2, 100);
   }
   ```

To hear something before you write any code, build the example that plays a tone:

```sh
examples/a2dp_tone/build.sh esp32c6      # or esp32c3, esp32s3
```

## Good to know

- Searching, connecting, starting and disconnecting wait until they are done, up to about 30 seconds for a connection.
  Call them from a task that may wait. `softbr_a2dp_cancel` from another task ends a search or a connection attempt early.
- `softbr_a2dp_write` takes 16-bit sound, mono or stereo, at any sample rate. With a timeout it waits until there is room,
  so a loop that reads a file runs at the right speed by itself.
- Your event callback runs in a task of the library. Keep it short, and don't call functions that wait in it.
- The volume goes from 0 to 127. If the headphones can't set it themselves, the library turns the sound down.
- Up to four paired devices are remembered over a restart.
- When something goes wrong, `softbr_a2dp_diag_text` writes a report that you can put into a log or a bug report.

## Limits

- It has one connection at a time.
- Music is sent as SBC. AAC files can go out as they are to headphones that take AAC. There is no aptX, LDAC or LE Audio.
- Your program can't use Bluetooth LE at the same time. Wi-Fi works next to it, but heavy traffic lowers the sound quality or
  causes gaps.
- An ESP32-C3 or S3 sends voice only over a connection that it made itself.
- It is not a qualified Bluetooth product.

## Documents

- [Integration](docs/integration.md): settings for each chip, PlatformIO, pairing, pitfalls, what error codes mean
- [API reference](docs/api.md): every function of the source and the sink; voice is described in [`softbr_voice.h`](include/softbr_voice.h)
- [Sink](docs/sink.md): outputs, buffer and clock, music and calls together
- [Features and memory](docs/options.md): leave out what you don't need, AAC, smaller buffers
- [Architecture](docs/architecture.md): the layers and the radio ports
- [All documents](../../docs/README.md): test results, how it works, tests and the profiler, notes on the chips

## Credits and licences

- This component's own code, and the larger changes and new files in `third_party/softbr`: GNU Affero General Public License, version 3 or later ([LICENSE](LICENSE), [NOTICE](NOTICE)), with an additional permission for Espressif's binary libraries ([ADDITIONAL-PERMISSION.md](ADDITIONAL-PERMISSION.md)). Whoever passes on a firmware that contains it also provides the complete source (application and build scripts included) under the AGPL, and with a consumer product what its owner needs to install a changed version. People who use the firmware over a network are offered that source too.
- Upstream Soft-BR engine, Classic host, and C6 adapter: `ernimen7/esp32-p4-c6-le-audio` (MIT License, tag v0.2.1). See [third_party/softbr/LICENSE](third_party/softbr/LICENSE) and [third_party/softbr/UPSTREAM.txt](third_party/softbr/UPSTREAM.txt).
- Packet coding, hopping, encryption and saved pairings have been written anew here from the Bluetooth specification; the function names and the format of saved pairings are upstream's. This and the other local changes (single-chip build, paging and more) are listed in [third_party/softbr/UPSTREAM.txt](third_party/softbr/UPSTREAM.txt).
- SBC decoder (`third_party/oi_sbc`, except the headers in its `shim/`, which are ours): Open Interface North America, from ESP-IDF v5.5.5 ([Apache License 2.0](third_party/oi_sbc/LICENSE)).
- Upstream's own list of third-party parts: [third_party/softbr/NOTICE](third_party/softbr/NOTICE).
- `port/esp32c6/cmake/`: adapted from the upstream project's `c6_firmware/cmake` (MIT License, as above; the changes under the AGPL); `ble_hooks.cmake` also contains a copy of ESP-IDF v5.5.5's `add_prebuilt_library` (Espressif Systems, Apache License 2.0) with one substitution.
- The `esp_hosted_cyberdeck_*` receive functions in `port/`: adapted from esp_hosted 1.4.0 (Espressif Systems, Apache License 2.0); [NOTICE](NOTICE) names the files.
