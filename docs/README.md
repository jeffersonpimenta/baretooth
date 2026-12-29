# Documents

To use the library, start with the [main page](../README.md) and the [component guide](../components/softbr_a2dp/README.md).
Everything technical is below.

## Using the library

- [Integration](../components/softbr_a2dp/docs/integration.md): settings for each chip, PlatformIO, pitfalls, limits
- [API reference](../components/softbr_a2dp/docs/api.md)
- [Sink](../components/softbr_a2dp/docs/sink.md): the board as a speaker, and music and calls together
- [Features and memory](../components/softbr_a2dp/docs/options.md): what each option saves, AAC, buffer sizes
- [Security in detail](security.md)

## What works

- [Test status](status.md): what has run on which chip, and what has not
- [Specification coverage](spec-coverage.md): Bluetooth Classic, layer by layer

## How it works

- [How it works](how-it-works.md): Classic packets on an LE radio
- [Architecture](../components/softbr_a2dp/docs/architecture.md): layers, radio ports, audio paths
- [Hardware hacks](hardware-hacks.md): what the chips had to be talked into
- [Optimisations](optimisations.md): what made it fast enough
- [Peripheral role](peripheral-role.md): being found and connected to, role switch, Secure Connections
- [Voice](voice.md): calls over HFP and HSP, with measurements
- [Related work](related-work.md): a comparison with the BBC paper

## Tests and tools

- [Tests, simulators and the profiler](testing.md)
- [Web player](web-player.md): its messages, building, testing and publishing it
- [voice_bench](voice-bench.md): options, commands and output
- [br_sniff](br-sniff.md): decoding Bluetooth Classic from radio captures

## Notes on the chips

- [ESP32-C3 baseband](c3-baseband-re.md): registers, Exchange Memory and the arbiter
- [ESP32-S3 map](s3-rwbt-map.md): the constants of the C3 port on the S3
- [ESP32-C6 port](../components/softbr_a2dp/port/esp32c6/PORT.md): the hook in the controller
- Timing as a peripheral: [ESP32-C3](re/c3-slave-timing.md), [ESP32-C6](re/c6-slave-timing.md)
- Radio model of the C3: [transmit sweep](stage3-sweep.md), [paging](stage3-paging.md)
