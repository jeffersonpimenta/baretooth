# voice_bench: options, commands and output

[`examples/voice_bench`](../examples/voice_bench) is a bench for the voice side of the library (`softbr_voice.h`, HFP 1.8 and
HSP 1.2).

## Options

Each is `-DNAME=value`, in `VOICE_BENCH_OPTS` or on an `idf.py` line of your own:

```sh
VOICE_BENCH_OPTS="-DVOICE_BENCH_WB=0" examples/voice_bench/build.sh esp32c3 ag AA:BB:CC:DD:EE:FF
```

| Option | |
|---|---|
| `VOICE_BENCH_AG=1` | the Audio Gateway; without it the Hands-Free unit |
| `VOICE_BENCH_PEER=AA:BB:CC:DD:EE:FF` | page that device at start and whenever the link is down (the ESP32-C3 and S3 send no voice as a peripheral: they must page) |
| `VOICE_BENCH_WB=0` | CVSD only, no mSBC offered |
| `VOICE_BENCH_SCO=1` | an AG asks for SCO (HV3) for CVSD instead of eSCO (EV3) |
| `VOICE_BENCH_HSP=1` | HSP only |
| `VOICE_BENCH_RING_TONE=1` | an AG's ring tone comes over the audio connection |
| `VOICE_BENCH_ECHO_CANCELLING=1` | says that its audio callbacks cancel echo (they do not): with it on both sides the HF asks the AG to leave its own off |
| `VOICE_BENCH_MUSIC=1` | music on the same link: an AG is also an A2DP source playing a 440 Hz tone, and a Hands-Free unit is also a sink counting breaks in it |
| `VOICE_BENCH_MUSIC_MS=N` | with it, the sink's jitter buffer in ms |
| `VOICE_BENCH_USB=1` | the received audio over USB too (`tools/sink_capture.py`, `tools/tone_check.py`) |
| `VOICE_BENCH_MANUAL=1` | no call by itself: console commands only |
| `VOICE_BENCH_DIAG=1` | on the ESP32-C6 the radio port's counters of the peripheral role every 5 s |
| `VOICE_BENCH_BURN_US=N` | the speaker callback spins N us for every packet: a test of a chip short of time |
| `VOICE_BENCH_HOP_FLIP=N` | as the central, a new hop map every N s while audio is up (every channel, 20 to 58 left out, the even ones): map changes during a call |
| `VOICE_BENCH_ACL_SECOND=1` | as the central, the ACL only in the second free slot of an instance, as a central of another make may send it |
| `VOICE_BENCH_ECHO=N` | L2CAP echo requests of N bytes (1 to 120), two in flight: a load for the ACL next to voice |

## What it does

Without `VOICE_BENCH_MANUAL` it runs a call by itself: once the service level connection is up the AG rings
(caller "5551234"), the HF answers, and the AG sets the audio up, again 2 s after it went down. The USB console takes
one-letter commands too (`?` lists them): `c [address]` connect, `d` disconnect, `a`/`o` audio on and off, `r` ring,
`y` answer, `h` hang up, `n [number]` dial, `g S M` gains, `t HZ` the tone sent, `s` status,
`z after interval` Sniff mode while no call is on (ms; `z 1500 500`). With
`SOFTBR_VOICE_CALL_OPTIONS`: `R number` ring from a number, `x 0` to `x 7` for two calls (end the other, end this one
and take the other, swap, join, connect them with each other; of joined ones end this one, hold the other, hold this
one), `k tones`, `v 0|1` voice recognition, `V bits` what the gateway's assistant does (1 listens, 2 speaks, 4 thinks),
`T id kind operation text` what it heard or says, `b percent` the headset's battery, `f 0|1` its safety mode,
`i which level` the phone's indicators. With `VOICE_BENCH_MUSIC`: `m 0|1` stops and starts the music.

The tones, at -12 dBFS: the AG sends 1000 Hz, the HF 440 Hz with CVSD (8 kHz) and 5000 Hz with mSBC (16 kHz).

## What it prints

Every 5 s, it prints the link, the service level connection, the codec, the call state, and the packets received, lost
and concealed. Under `air:`, it prints the controller's counters for the audio link (instances, good packets, nothing
heard, missed and why, instances given to the ACL by an ESP32-C3/S3 central, and the peripheral's lead). Under `cpu:`,
it shows the share of time spent on the packets (codec and concealment) and in the idle task, plus packets dropped
because the chip was short of time. Under `acl:`, it reports where the ACL went next to voice, the echo load, the hop
maps of the tests, and whether LMP fell back to SCO. It also prints the received tone, fitted in 20 ms blocks: its SNR
over the last 5 s and since the audio went up, the worst block, the level, and the blocks that are broken (below 20 dB)
or silent.

## Measured

Two boards, an ESP32-C6 and an ESP32-C3, side by side, 5 minutes each: see [voice.md](voice.md), "Hardware".
