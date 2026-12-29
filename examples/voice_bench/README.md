# voice_bench

Makes test calls between two boards and measures the sound. One board plays the part of the phone (the Audio Gateway), the
other that of the headset (the Hands-Free unit). Each sends a test tone as its microphone and measures the tone it
receives. With a real headset or phone instead of one of the boards, it measures what arrives at the board.

```sh
examples/voice_bench/build.sh esp32c6 ag                      # an Audio Gateway, found by the other side
examples/voice_bench/build.sh esp32c3 AA:BB:CC:DD:EE:FF       # a Hands-Free unit that pages that device
```

An ESP32-C3 or S3 has to make the connection itself, so give it the address of the other board.

Output goes to `build-<target>` (`build-<target>-ag` for the AG); flash with `idf.py -B <that> flash monitor`. The boards
then run a call by themselves and print every 5 s how it goes.

All options, the console commands and what the numbers mean are in [docs/voice-bench.md](../../docs/voice-bench.md), and what
was measured is in [docs/voice.md](../../docs/voice.md), "Hardware".
