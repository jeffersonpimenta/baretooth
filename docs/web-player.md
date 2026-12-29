# The web player: how it works, building and publishing

The [page](../web) finds the headphones, decodes the music files, sends the sound over the board's USB port and shows what the
board reports. [`examples/web_player`](../examples/web_player) is the firmware on the board. The page uses
[Web Serial](https://developer.mozilla.org/en-US/docs/Web/API/Web_Serial_API) and needs no server.

## Between the page and the board

The board has to be connected with the chip's own USB port (USB-Serial-JTAG), because the sound goes over it uncompressed
(176 KB/s). Everything is sent to the headphones as SBC at 44.1 kHz.

The page sends 16-bit PCM in short messages, each with a checksum over its header. ESP-IDF's driver for the USB port
drops what doesn't fit its buffer, so the board tells the page how much sound it has used, and the page never sends more
than fits. The board's buffer takes up to 64 KB and leaves 40 KB of memory to the library. On the C3 that makes 56 KB, a
third of a second.
[`web_proto.h`](../examples/web_player/main/web_proto.h) describes all messages, and [`web/src/proto.js`](../web/src/proto.js) is
the other end.

A program of your own can use the same messages. `examples/web_player/test/run.sh` checks the board's side of them on a computer.

## Build it

With Node.js 22 or later and [pnpm](https://pnpm.io):

```sh
examples/web_player/build.sh esp32c3      # and esp32s3, esp32c6: the firmware, with ESP-IDF v5.5.5
cd web
pnpm install
pnpm run firmware ../examples/web_player/build-esp32c3 ../examples/web_player/build-esp32s3 ../examples/web_player/build-esp32c6
pnpm run build                            # the page, in dist/
pnpm run build:single                     # the same as one file with the firmware inside, in dist-single/
pnpm run dev                              # while working on it
```

You can open the one-file version straight from a disk. `web/firmware/manifest.json` has the format of
[ESP Web Tools](https://esphome.github.io/esp-web-tools/), so the firmware can be installed with that too.

## Test it

```sh
cd web
pnpm test                                 # messages, resampler and player, with a simulated board
pnpm exec playwright install chromium firefox
pnpm run build && pnpm run e2e            # the built page in both browsers, with the same simulated board
```

Tried with real boards so far: an ESP32-C3 and a C6 in Chromium on Linux, and a C3 in Firefox 163 (Developer Edition)
on macOS.

## Publish it

The [workflow](../.github/workflows/web.yml) builds the firmware for the three chips, tests the page and keeps it as an
artifact on every push. If the repository has the variable `PUBLISH` with the value `on`, each push to the default
branch also updates two copies:

- the one-file page in the release `player` ([`web/scripts/release.sh`](../web/scripts/release.sh))
- the page on GitHub Pages, once the repository is public and its Pages source is "GitHub Actions"

The page contains the firmware, so if you publish it you pass on this library in binary form and have to offer the
source under the AGPL. The link at the bottom of the page leads to the commit it was built from; in a fork, change `REPO`
in `web/vite.config.js`. The licences of everything in the page and the firmware are in `licenses.txt`.
