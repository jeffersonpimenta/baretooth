# How it works

The ESP32-C3, S3 and C6 have a radio for Bluetooth LE and no Bluetooth Classic controller. BareTooth builds Classic's
Basic
Rate link layer in software ("Soft-BR") on the chip's 1 Msym/s LE radio. The Classic host (LMP, L2CAP, SDP, AVDTP,
AVRCP, an
integer SBC encoder and an SBC decoder) runs on the same chip. It does not use Bluedroid.

## Classic packets on an LE radio

- **The signal is nearly the same.** Classic's Basic Rate and LE's 1M mode both send one million GFSK symbols a second
  in the 2.4 GHz band. LE shifts the frequency further (about 250 kHz, where Classic asks for 140 to 175 kHz); the
  headphones and speakers tried so far accept that.
- **The radio reaches Classic's channels.** LE uses 40 channels 2 MHz apart and Classic 79 channels 1 MHz apart, but the
  radio also tunes to the ones in between.
- **A Classic packet fits inside an LE packet.** With LE's own whitening switched off, the radio sends the payload bits
  as they are. The library puts a complete Classic packet there and starts early, so that the Classic part begins on
  its time slot. The other device ignores what comes before it. To receive, the library tells the radio to look for a
  piece of Classic's sync word where it would look for an LE address.
- **The CPU does the rest.** Paging, frequency hopping, the 625 us time slots, checksums, retransmission, pairing and
  encryption all run as code on the chip, next to the audio codec.

The faster Classic modes (EDR) use a different modulation that this radio cannot send, so the link stays at 1 Mbit/s.
The
library takes over the LE controller.

## Where to read on

- [Architecture](../components/softbr_a2dp/docs/architecture.md): the layers, the two radio ports and the audio paths
- [Hardware hacks](hardware-hacks.md): what the chips had to be talked into
- [Optimisations](optimisations.md): what made it fast enough
- [Peripheral role](peripheral-role.md): being found and connected to, chip by chip
- [ESP32-C3 baseband](c3-baseband-re.md) and [ESP32-S3 map](s3-rwbt-map.md): the registers and tables that the C3/S3
  port
  uses
- [ESP32-C6 port](../components/softbr_a2dp/port/esp32c6/PORT.md): the hook in the C6's controller
- [Related work](related-work.md): a comparison with the BBC paper (NSDI 2026)
