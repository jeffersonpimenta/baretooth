# web_player

The program on the board for the [web player](../../web). You don't have to build it to use the player: the page installs it.

```sh
examples/web_player/build.sh esp32c3|esp32s3|esp32c6
```

Flash it with `idf.py -B build-<target> flash`. Connect the chip's own USB port (USB-Serial-JTAG), and not the port of a
USB-to-serial chip.

A program of your own can talk to it the way the page does. [docs/web-player.md](../../docs/web-player.md) and
[`main/web_proto.h`](main/web_proto.h) describe the messages.
