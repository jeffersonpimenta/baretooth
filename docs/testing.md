# Tests, simulators and the profiler

## Tests on a computer

The tests run on your computer with its C and C++ compiler, with ASan and UBSan. No board is needed.

```sh
make -C host test                                            # Soft-BR unit tests, upstream simulator, C3 radio model
components/softbr_a2dp/test/run.sh                           # SBC encoder and re-encoding, adaptive hop map
components/softbr_a2dp/test/sink/run.sh                      # the sink: decoder, jitter buffer, USB PCM, host
components/softbr_a2dp/test/voice/run.sh                     # voice: CVSD, mSBC framing, RFCOMM, HFP/HSP, SDP
components/softbr_a2dp/third_party/softbr/br_ll/test/run.sh  # Soft-BR engine unit tests
components/softbr_a2dp/third_party/softbr/br_ll/sim/run.sh   # upstream link simulator
components/softbr_a2dp/third_party/softbr/p4_bt_classic/test/host/run.sh   # Classic host
components/softbr_a2dp/third_party/softbr/c6/test/run.sh    # ESP32-C6 adapter crash guard
examples/web_player/test/run.sh                              # the messages between the web page and the board
python3 tools/test_br_sniff.py                               # the Basic Rate decoder for SDR captures (needs numpy)
```

## Fuzzing

Everything that reads a peer's packets has a libFuzzer target (clang on Linux; the number is seconds per target):
[`test/fuzz/host`](../components/softbr_a2dp/test/fuzz/host) for LMP, L2CAP, SDP, AVDTP, AVRCP and received media,
[`test/fuzz/stream`](../components/softbr_a2dp/test/fuzz/stream) for RFCOMM, HFP, the voice codecs, the bits off the air
and
the link layer (two engines over simulated air).

```sh
components/softbr_a2dp/test/fuzz/host/run.sh 60
components/softbr_a2dp/test/fuzz/stream/run.sh 60
```

## Radio model

`make -C host sweep` and `make -C host paging` print the first tables of [`docs/stage3-sweep.md`](stage3-sweep.md)
and [`docs/stage3-paging.md`](stage3-paging.md) again from the C3 radio model (into `host/build/`).

## The web page

The page has its own tests: see [web-player.md](web-player.md#test-it).

## Profiling a board

A build with `CONFIG_SOFTBR_PROFILER=y` ("BareTooth" > "Features" > "Profiler" in `idf.py menuconfig`) finds out where
the
processor's time goes on an ESP32-C3 or C6. From 40 seconds after the start it notes 2000 times a second which
instruction and which task the processor is at, three times until its memory is full, and prints the samples.
[`tools/profile.py`](../tools/profile.py) turns the printed log into shares of the time by part of the library, by task
and
by function:

```sh
idf.py build flash monitor | tee log.txt
tools/profile.py build/a2dp_sink.elf log.txt --json before.json   # and later, with another build:
tools/profile.py build/a2dp_sink.elf log.txt --compare before.json
```

`--callers` shows who calls a function and `--lines` which of its source lines take the time. The same build measured
twice differed by 0.1 points.
