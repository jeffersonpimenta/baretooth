# The peripheral role

Until now the engine was only ever the central of a piconet: it inquired, paged and polled. `br_ll/br_slave.c` adds
the other side, so a board can be found and connected to: inquiry scan, page scan, the peripheral's page response,
and the connection as the peripheral (Core Spec Vol 2 Part B 8.3 to 8.5). A2DP roles do not depend on it (a central
can be the sink and a peripheral the source), but a phone or another board can only open a link to a board that
scans.

Status: runs in the two-engine simulator (`br_ll/sim/sim_duplex.c`) in both directions. It runs on the ESP32-C6
(2026-12-16, see "On the ESP32-C6" below), where an ESP32-C3 central finds it, pages it, pairs, encrypts and runs L2CAP
and SDP with it. It also runs on the ESP32-C3 since 2026-12-22 ("The ESP32-C3 as peripheral" below), where an
ESP32-C6 central pages it and streams to it. The S3 shares the C3's port: built, not run. As the central the C3 takes
3-slot packets from any peripheral since 2026-12-18 ("3-slot packets into the C3").
`softbr_a2dp_set_scan(discoverable, connectable)` turns it on from the public API.

## The timing problem

A peripheral answers 625 us after the start of the packet it answers. A full 1-slot packet ends about 370 us after
its start, so the answer has to be on its way about 250 us after the end of the packet, and its ARQN bit depends on
whether that packet's CRC held. The C3 needs about 225 us from a decision to the air, the C6 107 us (Espressif's fast
path) to 199 us (an ordinary scheduler insert) (docs/re/c3-slave-timing.md, docs/re/c6-slave-timing.md). Building
and ciphering a packet takes longer than that, so:

- every answer is built before the slot: the data packet in flight (or the next one), a NULL, and the packet after
  the one in flight for when the central acknowledges it. Each is built for an answer after a 1-slot packet and, when
  the central sends 3-slot packets, after a 3-slot one. Without that last one the answer to an acknowledgement is a
  NULL, and a central with nothing to send then waits its POLL interval: 157 kbit/s from the peripheral with
  3-slot packets, 304 with it;
- the radio interrupt decodes the central's packet with masks worked out before the slot (`br_fast.c`: header, HEC,
  2/3 FEC, payload, CRC, E0 keystream precomputed) and picks the answer, writing only its header;
- the RX slot takes exactly the longest packet expected (`max_len`): 40 bytes after the modem's length byte for a
  1-slot packet, 197 for a 3-slot one, so the RX ends with the packet instead of at a length the sync word decides.
  The engine switches between the two by what it hears: any 3-slot packet in a 1-slot window switches to long
  windows, a 1-slot packet in a long window back to short ones. Each switch costs one retransmission;
- the answer goes one slot after the packet as it arrived (its time stamp), not as it was expected, so drift after a
  fade does not put it off the grid;
- while encryption is starting, a packet of the central that fails its CRC under decryption is tried in clear. The
  central sends LMP_start_encryption_req in clear and sends it again in clear when our acknowledgement is lost;
  without this the link stayed on NAKs for good (found by sim_duplex at 1% loss). The link is reported encrypted
  (BR_VSEVT_ENC_STATE) when the first encrypted payload of the central has come through, and nothing is taken in clear
  after that: a device that has only copied the address of a paired one can ask for encryption too. The host asks the
  central for its name (or version) right after LMP_accepted, so that such a payload comes soon.

## What a radio port provides

```c
int (*schedule_rx_reply)(void *ctx, const br_radio_rx_req_t *rx, const br_radio_tx_req_t *reply_hint);
const br_radio_tx_req_t *br_engine_pick_reply(br_engine_t *eng, uint32_t rx_tag, const br_radio_rx_ind_t *ind);
```

- At the end of such an RX (packet or not) the port calls `br_engine_pick_reply` from its interrupt and sends what it
  returns at the packet's `anchor_us`, or reports it with `br_engine_on_tx_done(tag, skipped = true)` when it cannot
  make that time. Then `br_engine_on_rx_done` as usual; the order of the two reports does not matter.
- `rx_timestamp_us` must be the start of the received packet (its slot boundary as the sender had it): the
  peripheral follows the central's clock with it.
- `max_len` caps the bytes taken after the modem's length byte.
- Once `br_engine_pick_reply` has been called for a packet, the exchange counts, whatever happens to its report: the
  packet may be acknowledged then, and our next one on its way. When the report comes as skipped, or not at all and the
  engine gives up waiting, or when a call's slots are set up anew and everything queued is cancelled, the engine works
  the exchange off from what the interrupt decoded (`br_slave_give_up`). Until 2026-12-25 it forgot such an exchange:
  the central's packet was lost although it had been acknowledged, and our next PDU went out with a SEQN the central had
  already seen, so it was acknowledged and dropped. A central has no such gap: it acknowledges a packet only when the
  packet has been taken.
- The reply hint is for the scheduler's reservation only.

Scanning uses the same call. An ID is answered at its arrival plus 625 us; if the port reports that answer as
skipped, the next windows are laid on the central's slot grid learned from the ID (the central's train comes back to
the same frequency every 10 ms or so), so the answer can be queued together with the window.

## Simulator results

`sim_duplex` runs two engines with their own clocks (20 ppm apart), 1% packet loss, a radio lead of 192 us, an
answer turnaround of 200 us and 50 us from the radio interrupt to the engine task. Both roles on both nodes:

| Step | Result |
|---|---|
| Inquiry (one answer) | 0.65 to 0.73 s |
| Page, with the inquiry's clock offset | 0.05 s |
| LMP both ways | ok |
| 1-slot frames, central to peripheral / back / both | 77.5 / 76.8 / 154.6 kbit/s |
| 3-slot frames, central to peripheral / back / both | 302 / 304 / 466 kbit/s |
| E0 encryption started by the central, 3-slot both ways | 460 kbit/s |
| AFH, 40 of 79 channels, both ways | 462 kbit/s |
| Stream of 668-byte frames, central to peripheral | 257 kbit/s |
| Supervision timeout on the peripheral | 5.00 s |
| Arrival of the central's packets against expected | within 2 us |

The same script passes with 5% loss and 40 ppm, with turnarounds from 107 us to 240 us, with the clocks crossing
2^31 us and wrapping at 2^32 us (`--clock-start`), and in a sweep of 48 seeds with 1 to 4% loss, 0 to 40 ppm and
turnarounds from 107 to 232 us (`host/Makefile` runs five of these). At 260 us the
acknowledgement of the central's FHS can no longer be sent (its capture ends 253 us before the answer is due), so no
connection is made: that is the hard limit, and the C3 is within about 25 us of it.

`sim_duplex --no-report 1` loses the reports of 1 % of the peripheral's exchanges, or gives them as skipped, while numbered
frames and LMP PDUs go both ways: each has to come once and in order. In a second part the slots of a call are taken off
and set up again at the moments an answer has just been picked. Before the rule above every one of 12 runs lost some of
the central's frames and some of the peripheral's came twice or not at all; since then 15 of 15 are complete.
`test/test_late_report.c` checks the same rule one exchange at a time.

## On the ESP32-C6

The port (`c6/main/br_c6_radio.c`, `br_c6_schedule_rx_reply`) rests on probes of the closed controller
(`docs/re/c6-slave-timing.md` section 12) and works like this:

- The RX item and, behind it in the controller's queue, a TX item for the expected answer, built from the reply hint.
  The TX item is queued without its TX-ready bit: the baseband passes it by and sends nothing unless it is set.
- The controller's radio interrupt calls a hook of the port first. The END interrupt of the RX item (1 to 2 us after
  the reception ends, or the empty window) calls `br_engine_pick_reply`; when it returns a packet, the port writes it
  into the TX item and sets the bit. The bit counts at the item's word 2, 41 us before its frame; the length and the
  bytes are read while it sends.
- An answer that belongs at another time than the item was queued for (a scan window hears its ID anywhere in
  1.25 ms) gets new times, and the timeline is restarted at it, as the controller's own single-step mode does.
- The modem takes every packet to the end its sync word's length byte gives: P + 81 + 8 L. For the derived addresses
  (L = 46) that is P + 449, 176 us before the answer is due. A length limit below L does not cut the packet but drops
  it at the length byte; ID windows use that (limit 1): the ID is known at P + 57, from 40 of its 64 sync word bits.
- RX items start at their time (word 0 bit 22 clear), and their search ends with the last packet start the engine
  waits for.
- Reply items are queued with the controller's insert limit lowered to 30 us for that one call.

Results with an ESP32-C3 board as the central (`examples/a2dp_tone`, `-DA2DP_TONE_INQUIRY=1` and
`-DA2DP_TONE_PEER=<address>` on the C3, `-DA2DP_TONE_SCAN=1` on the C6):

| Step | Result |
|---|---|
| (i) Inquiry | the C3 lists the C6 (class 0x2C041C) in 4 of 4 inquiries of 10 s; the C6 heard 52 IDs and answered 51 in 45 s (one waits for the random backoff) |
| (ii) Page | 27 of 27 links up on both sides (HCI Connection Complete) in three runs of 75, 130 and 280 s; in the last, 15 page IDs heard, 15 answered, 15 FHS acknowledged |
| (iii) LMP | version, features, name; Secure Simple Pairing (P-192 public keys in encapsulated PDUs, DHKey check) with a new link key saved on both sides, later links authenticated with it; E0 encryption on |
| (iv) L2CAP, SDP, AVDTP | signalling and SDP channels configured, the C3's service search for an audio sink answered (empty), an AVDTP channel opened and its discover answered |
| Answer timing | 136 exchanges seen whole by the sniffer: the answer starts 625 + 0.28 us after the central's packet (sd 0.74 us, -1.2 to +1.7 us); 136 of 136 within 10 us |
| Robustness (280 s run) | 48 362 packets of the central heard and answered, 0 late, 1 skipped by the radio, 0 windows without an END interrupt, at most 18 us from END to the answer on its way; the central heard 44 874 answers with a good header, 313 payloads with a good CRC, 350 acknowledgements and 0 NAKs; no crash in the three runs |

The answer timing was taken with the central's POLLs every 4 slots and AFH on 20 channels (2432 to 2451 MHz,
`-DA2DP_TONE_DENSE=1` on the C3) and the sniffer centred on 2439 MHz (`tools/br_sniff.py --addr <central> --lt-addr 1`),
so that the packet and its answer are on one frequency inside the sniffer's 15 MHz. Before the stamp was calibrated
(`BR_STAMP_US`, 40 to 43) the same measurement gave +3.10 us (sd 0.82, 72 exchanges).

The C6 heard 80 % of the central's POLLs (48 362 of 60 448): its next window is queued only once the last one is
reported, with a lead that includes the time to build the answers (up to 600 us in this run; 1600 us now), and so it misses some central slots.

The ladder stops at AVDTP. The C6 runs the A2DP source runtime, whose SDP server has no A2DP sink record and whose
AVDTP endpoint is a source. The C3 finds no audio sink and closes the link after 12 s (`the device did not open the
audio channel`, reason 0x16); the C6 then ends its side by supervision timeout (0x08). The sink runtime is separate
work.

The C6's host accepts the central's LMP_max_slot_req for 3 slots (seen in every link): the C3 only sent 1-slot packets
here, but a central with more to send would use 3-slot ones, which the C6 cannot take (next paragraph).

Receiving 3-slot packets needs a central whose sync word has room for them: see "3-slot packets into the C6" below,
which our own addresses now have. Any other central is held to 1-slot packets with LMP_max_slot (until 2026-12-19: see
"3-slot packets from any central"). A central whose L is large (a phone's random LAP) keeps the receiver on
longer than the answer allows; a shifted 32-bit window of the sync word as the access address moves the length byte
(probe: the correlator locks on sync word bits 4 to 35), which is the way to try next.

## The ESP32-C3 as peripheral (2026-12-22)

The rwbt port (`port/rwbt/br_c3_radio.c`, "Peripheral role") now has `schedule_rx_reply`. The static notes
(`docs/re/c3-slave-timing.md` 1 to 10) expected the C3 to fail the slot. A reception runs to the end of the length
byte's bytes (P + 125 + k + 8 L), an item's control structure and length are read at its pre-fetch 150 us before it,
and a push straight into the ROM ring needs about 220 us. With the C6's sync word (L = 46 at offset 0, 201 at
offset 8), the window is still on the air at the answer's pre-fetch for 1-slot and for 3-slot packets. The probes of
section 11 of that note showed what the hardware does instead:

- **priority decides**: an item at priority 31 starts on time even when the item before it, at the arbiter's priority
  5, is still on the air at its pre-fetch (an item at priority 0, as the old direct pushes had, is always skipped);
- **the bytes are read while the packet goes out**: the payload of a pushed item can still be changed 25 us before
  it starts; its length, header byte, channel and access address are read at the pre-fetch.

So the answer is queued from the central's header, not from its whole packet:

1. The window is an RX item queued through the arbiter, or pushed straight into the ROM ring when it starts in less
   than the 872 us the arbiter wants and nothing else of ours is queued (`docs/hardware-hacks.md` 114). It uses the
   offset `br_pick_offsets` gives for the central's sync word (1-slot windows: a length byte of 40 or more; 3-slot
   windows: 196 or more), as for the C6.
2. A timer looks into the buffer the packet lands in (marked with a fill byte when the item starts; 8 us a byte). Once
   the header is in, it reads the packet's start off the next byte to land (within 0 to 3 us of the RX descriptor's
   time stamp, which only comes at the end). Then `br_engine_reply_guess` gives the answer's channel, slot and packet
   (the one the pick will take: data, the next packet or a NULL, from the header's ARQN and FLOW; its ARQN is a NAK
   until the pick). The answer item is pushed into the ROM ring at priority 31, at least 230 us before it, with that
   packet as a stand-in: one slot after a 1-slot packet, three after a 3-slot one, so a 1-slot packet in a long window
   is answered too (`answers_early`).
3. When the packet is in (a second look, or the RX interrupt, whichever comes first), `br_engine_pick_reply` picks the
   real answer and its ARQN, and its bytes are written over the stand-in up to 30 us before it starts. Answers have the
   access address on sync word bits 0..31 and are padded to the length byte there (46 bytes for our addresses), so all
   1-slot answers have one length and only bytes change. A central whose byte there is not 40..66 gets answers with the
   sync word in the payload, framed as long as the longest packet of the slot (47 bytes, or 55 with a MIC, for 1-slot
   packets; 204 for 3-slot ones).
4. An answer the engine does not want after all goes out with a broken access address (written before the pre-fetch),
   or after the pre-fetch with its first payload bytes broken (an FHS whose CRC failed: its ID is pre-fetched before the
   FHS is in), and is reported skipped.
5. ID windows (inquiry and page scan) stop at the length byte (`RXMAXBUF` 0, LEN_ERR 117 us after the ID) and answer
   from the RX interrupt, 400 us ahead.

Five things only the link showed:

- An answer goes on the air 9 us after its item's start (`0x60031090[6:0]` = 8): the sniffer saw the answers 8.4 us late
  before that was taken off.
- A TX item (format 2, an LE central's connection event) listens after its packet (IFS 150 us and a search). After a
  padded answer that search lies on the central's next slot. While a C6 streamed, it took the central's next packet
  after 1 277 of 1 283 answers, the LE event went on at priority 31, the windows behind it were skipped, and links went
  deaf until their supervision timeout. The answer's CS now has `RXMAXBUF` 0 and a one-slot maximum event time: the item
  is over just after the central's access address (682 us after its start).
- An empty format-29 window searches again and again until its abort takes effect, and caught the central's packet of
  a later slot; taken as this slot's, it moved the engine's clock by a slot pair. Receptions that start outside the
  window are not taken now.
- The modem sets the PDU header's SN and NESN bits of every packet it sends, and with the access address on sync word
  bits 0..31 those are sync word bits 34 and 35: two bit errors in every answer. Data packets pass (the engine allows
  three in bits 32..63), but the central's check of an ID allows two, so most FHS acknowledgements were lost and with
  them most pages (14 page IDs heard and answered, 7 FHS, 1 link in run rc3). IDs keep the sync word in the payload.
- A queued answer at priority 31 ends a reception that is still running before it at the pre-fetch abort instant
  (`TIMGENCNTL[25:16]`, 200 us before the answer after init). With the ID in the payload framing (60 us before its slot)
  that cut the central's FHS 10 us before its end: 27 of 27 FHS failed their CRC. While an answer is queued the port sets
  that instant to 165 us.

### Results, ESP32-C6 central to ESP32-C3 peripheral

Answer timing was measured with `examples/a2dp_tone -DA2DP_TONE_PEER=<C3> -DA2DP_TONE_DENSE=1` on the C6 (POLLs every
4 slots, AFH on 20 channels) and the S3 sniffer on 2441 MHz, over 150 s with the C6 paging the C3 again and again (each
link closed after 12 s: both run the source). In run t2 (the final code), 189 POLL/answer pairs were seen whole: the
answer was 625 - 1.20 us after the POLL (sd 0.54 us, -1.89 to +1.60), and 189 of 189 were within 10 us. Run t1 (before
the last two changes) saw 218 pairs at +1.15 us (sd 0.31). The C3 put 64 868 landing estimates within 0 to 3 us of
their RX stamps (t1). Paging in t2: 13 page IDs heard and answered, 9 FHS, 9 links (before IDs kept the sync word in
the payload: 14, 7, 1).

Row C of the test matrix: `examples/a2dp_tone -DA2DP_TONE_PEER=<C3>` on the C6 (source, central) to `examples/a2dp_sink
-DA2DP_SINK_USB=1 -DA2DP_SINK_WAIT=1` on the C3 (sink, peripheral, PCM over USB to the bench computer), the C6 pages
the C3 (no inquiry), 600 s (run rc3):

| | |
|---|---|
| Link | one, 584 s of streaming, no disconnect |
| Media packets sent / dropped at the source | 34 974 / 0, no PCM underrun |
| Bitpool | 42 at the start, 34 from the rate control's first steps on |
| Packets at the sink / lost / buffer underruns | 34 931 / 0 / 0 |
| Central packets heard by the C3 / of them 3-slot | 104 894 / 104 794 (every one heard was answered but one, late) |
| Answers pushed / late / skipped by the radio | 104 916 / 0 / 0; the window never cut, 1 reception outside its window dropped |
| CRC errors at the C3 | 2 |
| Interrupt time | look 139 us at most, pick and write 92 us |
| Recorded tone (`tools/tone_check.py`) | 440.017 Hz; 570 breaks, 3.77 s in all, against 772 blocks of 5.8 ms (4.5 s) that the board's USB writer gave up while the sink's buffer never ran dry; `sink_capture.py` saw no gap in the block numbers, so it could not mark them |

Again with the code merged then (the ID framing and the pre-fetch abort of the last two items above), 600 s (run rc4):
one link, no disconnect, 34 176 media packets sent at bitpool 34 (28 at first), and 34 625 at the sink (its log runs
about 8 s longer than the source's). However, 88 were dropped at the source and 258 lost at the sink, with 2 buffer
underruns, all in the first 5 s of the stream. The C3 heard 104 080 central packets (103 969 of them 3-slot), with 1
answered late. rc3 had no such start, and a run after the merge (m2) lost two links by supervision timeout in its first
45 s. The cause was the peripheral's listening grid ("The listening grid and the review" below). The answer counts of
these runs were taken before the RX and end interrupts stopped handing every reception to the port twice: the landing
estimates (64 868 in t1) and the IDs heard were counted twice.

Before the fixes above, the same rows lost links by supervision timeout in their first seconds (5 of 13 links, runs c3
and t1) and one 10-minute attempt ran at bitpool 10 with 403 packets lost (rc2).

### The listening grid and the review (2026-12-22, later)

**Why links ended in their first seconds.** The C3 queues one exchange at a time, 872 us ahead (300 since 2026-12-25), with its answers built
first (about 700 us); after an empty window its next window is the central slot but one (`docs/re/c3-slave-timing.md`
13). So it listens to every second central slot at best, on the same half of the pairs for as long as it hears nothing.
Our C6 central, with work to do, also sends every second slot (and an idle central polls every 24 slots, a multiple of
two): once the two were on different halves, neither heard the other until the supervision timeout. Run ns1 (the merged
code with the counters below, the S3 sniffer on 2434 to 2448 MHz) showed it. Six new connections in a row never heard
the central's POLLs (16 empty windows each, then newconnectionTO). Next came a link whose windows stood on one half
(1 057 of 1 154) while every central packet the sniffer caught for 5.3 s (18, one LMP PDU sent again and again with
SEQN 0 and no acknowledgement) was on the other. That left 1 134 empty windows in a row before the grid moved by
chance. It also explains the page responses of m2 (FHS acknowledged, no link) and rd4 (one packet heard, then nothing).
The bench order was not the cause: ns1 started from a clean state (the C6 silent in its ROM loader while the C3 booted,
`rowc.sh`).

**The fix** (`br_slave.c`, `docs/hardware-hacks.md` 99): when the earliest slot the radio can make is not the central's
next one and the window before was empty, one central slot more at random. On a link only after three empty windows in a
row: after every one (run ph1) the grid also left a streaming central's own rhythm, 38 % of the windows heard, bitpool 15
and 111 packets dropped at the start. In a new connection after one (newconnectionTO is 32 slots). `sim_duplex
--c3-periph` (peripheral lead 1300 us, central 1000 us, an idle link of 8 s, then the streams) reproduces it. Before
the fix, no frame of a 1-slot stream arrived in 5 s (or, with a central lead of 1400 us, no LMP PDU after the page).
After it, the streams run (75 kbit/s each way with 1-slot packets, 300 kbit/s central to peripheral with 3-slot ones)
and the idle link holds. Counters per exchange (`softbr_port_rw.c`): windows and packets heard by half of the pairs,
the longest run of empty windows, the phase steps, and the gaps between windows and between packets in central slots.

**Row C with the fixes**, from a clean start (`rowc.sh`: `examples/a2dp_tone -DA2DP_TONE_PEER=<C3>` on the C6,
`examples/a2dp_sink -DA2DP_SINK_USB=1 -DA2DP_SINK_DIAG=1 -DA2DP_SINK_WAIT=1` on the C3). Run f1c1 used the code before
the last change (which only moved the report of a reaped answer item to the poll task; none was reaped). Before it,
ph3 ran for 150 s: one link from the first page, bitpool 34, 9 707 packets, none lost, no underrun, longest run of
empty windows 22.
Two more 600 s runs from a clean start with all the fixes (i3 and i4, after the merge with the voice fixes) did not
repeat the clean start of f1c1:

| | i3 (600 s) | i4 (600 s) |
|---|---|---|
| Link | the first ended with 0x08 at 14 s, while being configured; the second (0.5 s later) held | one link, no disconnect |
| Media packets sent / dropped at the source | 31 560 / 0, bitpool 34 at first, 28 at the end | 30 287 / 41 (all in the first minute), bitpool 28 throughout |
| Packets at the sink / lost / buffer underruns | 32 036 / 0 / 0 | 31 300 / 41 / 2 (all in the first minute) |
| Recorded tone | no break (the USB writer's 833 dropped blocks aside) | breaks only at the USB writer's 5 258 dropped blocks (the bench computer was busy with other work) |

The start of a link is better than before the grid fix (one early link lost in two runs, against two to six), but not
solved, and both streams settled at bitpool 28 where f1c1 kept 34.

| | f1c1 (600 s) |
|---|---|
| Link | the first page (one FHS heard), at 9.2 s; no disconnect |
| Media packets sent / dropped at the source | 35 340 / 0, bitpool 34 throughout |
| Packets at the sink / lost / buffer underruns | 35 603 / 0 / 0 |
| Windows / packets heard (3-slot) | 178 045 / 106 932 (106 812), 60 % |
| Longest run of empty windows | 28 |
| Answered late / pushed late / skipped / broken late | 1 / 0 / 0 / 0 |
| Interrupt time | look 139 us at most, pick and write 92 us |
| Recorded tone (`tools/tone_check.py`) | 440.024 Hz, no break (the USB writer's 358 dropped blocks aside) |

The central sends a DH3 every 3.75 ms (packet to packet: 3 central slots in 81 570 of 82 073 pairs heard in a row), and
the C3 follows it there (the next window 3 central slots on after 96 235 of 106 932 packets heard).

**The review.** An independent review of the peripheral code listed eight defects. Each was checked; what was found and
changed:

1. `br_engine_reply_guess` took the data packet (or a NULL) whatever the header's ARQN and FLOW, while the pick takes
   the next packet after an acknowledgement, or a NULL. That gave a 1-slot stand-in for a 3-slot answer, or a 3-slot
   one around a NULL that would have run into the central's next slot. `sim_duplex` now checks the guess's slots,
   length and packet against the pick: 7 disagreements in slots and 3 033 in packet in the default script before, none
   after. The guess now takes the packet the pick will (`sl_which`).
2. An FHS whose CRC failed was acknowledged all the same (its ID was pre-fetched before the FHS was in): now cancelled
   through the payload bytes (`docs/hardware-hacks.md` 100). Not met in the runs (counter `broken late` 0).
3. The answer item's slot was also the pool's fourth TX slot (pool pairs 4), its buffer EM offset 0 when the controller
   gave fewer than four, and a reaped answer left its state behind: kept out of the pool, checked, cleaned up
   (`docs/hardware-hacks.md` 101). Default 2 pairs: not met on hardware.
4. A pick whose answer was not queued (its push late) and an answer cancelled after the pick were not reported as
   skipped: now they are. Not met in the runs (pushes late 0).
5. Centrals whose length byte at offset 0 is not 40..66 (most phones) get answers with the sync word in the payload. The
   pre-fetch abort after a 3-slot packet leaves 9 to 13 us after a full DH3's last byte (not a race, but thin), and the
   look's `+ k` is the landing offset, not a mistake; answers padded to a byte of 64 to 66 end 21 us before the next
   slot, inside it. Measured on hardware with our own central (`-DSOFTBR_C3_IN_PAYLOAD=1`) at the 165 us abort instant:
   5,070 answers pushed, 5,069 sent, 0 late, 0 lost.
6. The arbiter's start callback now takes `s_mux` (on one core the look's interrupt cannot enter it: same core, lower
   or equal level). The window's buffer is marked again when the answer item's receive phase frees its descriptor
   (46 391 times in f1c1; the start callback, later, did it before). The look is armed from the start callback when the
   buffer showed up only then. A look that gives up leaves the reception to the RX interrupt by design.
7. The RX and end interrupts both handed every reception to the port: counts doubled (above). Once now.
8. The README quoted rc3 while rc4 lost 258 packets: this section and [status.md](status.md) give the runs of the final code.

Answer timing: not measured again. The attempt with a streaming central in its measurement mode (`-DA2DP_TONE_DENSE=1`:
POLLs every 4 slots, AFH on 20 channels, DH3s of 168 bytes, run f1t) caught only 2 packet/answer pairs (+0.09 us on
average): a DH3 and its answer 1875 us later do not fit one 1 ms capture. It also streamed badly (14 % of the windows
heard, bitpool 10, 2 725 packets lost). The C3 had a data packet in nearly every answer, its answers took 1 093 us to
build, and its window after each DH3 came one central slot after the central's next packet. Not looked into further; the
row C setup without that mode is the one above. The method of run t2 (both boards sources, POLL/NULL pairs) is the one
to repeat.

### What this does not cover

- The C3 arms one exchange at a time and builds its answers first, so it hears at most every fourth slot of the
  central: with 1-slot packets from the C3 (row D: a C6 central took nothing longer then) that is a DH1 every 2.5 ms,
  about 86 kbit/s of payload. This was measured in row D (`examples/a2dp_sink -DA2DP_SINK_PEER=<C3>` on the C6, sink
  and central, to `examples/a2dp_tone -DA2DP_TONE_SCAN=1` on the C3, 600 s, run rd4). The C3 heard 212 330 packets of
  the central (92 % of its windows, one every 2.6 ms) and answered every one, 212 223 of them with data (82 kbit/s of
  DH1 payload). The source's rate control went from bitpool 28 to 10, and the sink got 11 822 media packets and lost
  1 865 (4 buffer underruns, 60 s of breaks in the recording). Four links dropped by supervision timeout in the first
  minute before one held for the rest (the listening grid of "The listening grid and the review", before its fix; row D
  was not run again). Two runs of half a minute with entries 113 and 114 (2026-12-25, a C6 central of before, which
  takes 1-slot packets only) brought 617 and 628 media packets to the sink with 8 and 0 lost, where the code before
  brought 205 and 207 with 460 lost; still at bitpool 10, and with 22 buffer underruns. So the C3 as a peripheral
  source is not supported for audio with a central that takes 1-slot packets only: the workaround is the C3 as the
  central (row A, or a role switch), where it sends 3-slot packets.
- To a central that takes 3-slot packets the C3 is a good source as the peripheral (2026-12-25, the C6 takes them now): row
  D again, 50 s, ran at bitpool 42 for the first 7 s and 34 from then on, 2,655 packets sent, none dropped. It
  hears a packet in 96 % of its windows, one in 3.75 ms, and two thirds of its answers carry data. Before it got
  there, such a central crashed it (`docs/hardware-hacks.md` 112), and then nothing it sent was acknowledged (113).
- As the sink of a C6 the C3 fell from bitpool 35 to between 10 and 20 within seconds in most runs of 2026-12-25, with nothing
  lost: it heard every second packet only. Three reasons in the slot rule (113) and windows that came too late for the
  arbiter (114). Since then bitpool 28 to 42 for as long as the runs lasted (25 to 32 s, 8 runs, none lost, no underrun).
- The two sync word bits the modem sets in every answer (sync word bits 34 and 35, the PDU header's SN and NESN) cost
  two of the three bit errors the engine allows in bits 32..63; a phone's correlator may count them too. Which CS field
  the modem takes them from was not found.
- A central other than our C6 (a phone, a computer) has not been tried; the S3 has not been run.
- Voice with the C3 as the peripheral: `br_engine_reply_guess` knows ACL and FHS windows only, so a voice window's answer
  is picked at the RX interrupt, too late to be queued (the EV3 window's reception runs to P + 493): the C3 sends no
  SCO or eSCO packets as the peripheral yet.

## The name in the answer to a search (2026-12-24)

`softbr_a2dp_set_scan` and `softbr_a2dp_sink_set_scan` with `discoverable` also hand the controller an extended inquiry
response (Core Spec Vol 3 Part C 8): the services as a list of 16-bit UUIDs (the A2DP sink or source and AVRCP, or the
headset's or the phone's side of calls) and the device name. It goes out right behind the FHS, 1.25 ms after its start, in
the shortest of DM1, DH1, DM3 and DH3 it fits into; a sink's name of up to 17 letters fits into one slot. A longer response than
183 bytes is refused with 0x36, as the C6 and C3 send no 5-slot packets; ours is 73 bytes at most.

The other way, a search asks for the responses (`HCI_Write_Inquiry_Mode` 2). A device is reported at its first FHS or with
its response, whichever is there first, and once more when the response comes later. 25 of 25 searches of 2.56 s found the
board with its name and services, with the C3 searching for the C6 and the C6 for the C3.

`SOFTBR_EIR` off leaves out both ways.

## Pairing with a yes (2026-12-24)

By default a device that may pair does (Just Works): while the board is discoverable, anybody in range. With
`softbr_a2dp_set_pairing` the application decides (Core Spec Vol 3 Part C 5.2.2, Vol 2 Part C 4.2.7):

| This board | The other device | What happens |
|---|---|---|
| `SOFTBR_A2DP_PAIRING_DISPLAY` | display and yes/no (a phone) | both show the same six digits; paired when both users have said yes |
| `SOFTBR_A2DP_PAIRING_DISPLAY` | keys only (a keyboard) | the board shows six digits, they are typed there |
| `SOFTBR_A2DP_PAIRING_KEYBOARD` | a display (a phone) | it shows six digits, they are typed on the board |
| `SOFTBR_A2DP_PAIRING_KEYBOARD` | keys only | a number of the user's own, the same one on both |
| any of them | neither (headphones, a speaker) | paired at once when the board connects; when the device connects, one question without a number |
| any of them | from before Bluetooth 2.1 (a PIN) | the same as the line above |

Only the numbers prove that nobody sits between the two. They do because of the order of the messages: the side that
answers commits to its random number before it sees the other's, so a third device cannot pick one that makes the digits
match. Each message is therefore taken once and at its place; a second public key, a random number without a commitment or
a PIN in the middle of it is refused with 0x24, and so is a PIN from a device that has Secure Simple Pairing at all. The
keys and random numbers of a pairing are wiped when it ends.

Every question has a number of its own (`id`), which its answer gives back: a yes that comes after the question is over
never counts for the next device.

The link stays up while the users think: 25 s for ours, after which it counts as a no, and `softbr_a2dp_connect` waits as
long. A device that is paired already is not asked about again.

A number typed on one of the two is proved bit by bit, in 20 rounds: each side first commits to a bit and then shows it, so
one that guesses has one try and learns nothing but the first wrong bit. On the typing side nothing that depends on the
number goes out before Enter, and a device that goes on without waiting for it is refused with 0x24 (otherwise it could
get through the rounds with the number that nobody has typed yet, 0). The application passes single keys
(`softbr_a2dp_pairing_key`), and the other device is told of each one (`LMP_keypress_notification`), not which it was.

Between the C3 and the C6, with yes, no, late and missing answers on either side and every fifth round without a display:
24 of 24 rounds as they should be with the C6 as the source and 24 of 24 with the C3, the same six digits on both boards
each time. A pairing with both answers at once takes 1.3 to 1.7 s, one with an answer after 14 s goes through as well, and
one that nobody answers ends after 29 s. A phone's display has not been tried.

The typed number, C6 as the source and C3 as the sink and the other way round, 27 cases twice each: 54 of 54 as they should be
in both directions. Keys against a display on either side, keys against keys, and keys against a button or nothing; the
number typed slowly, sent all at once, mended with Back, one digit wrong, given up in the middle, refused on the side that
shows it, and never typed. A right one takes 2.4 to 6.7 s with the typing, a wrong one ends the pairing. When the side
that shows the number says no, the one that types hears of it with its next message, or after 25 s.

`SOFTBR_PAIRING_CONFIRM` off leaves the questions out.

## Pairing with data passed another way (2026-12-25)

`SOFTBR_OOB`, off by default (Out of Band, Core Spec Vol 2 Part H 7.2.2, Part C 4.2.7.3.5). One device hands the other a
block of up to 119 bytes over NFC, a cable, a QR code or another radio: `softbr_a2dp_oob_create` makes it,
`softbr_a2dp_oob_accept` takes it. For each curve it carries a hash of the public key that the device will pair with, and a
secret:

- the one that has the block checks the key that comes over Bluetooth against the hash, so nobody can put another in its
  place;
- the one that made the block learns from the secret that the other side has read it.

One direction is therefore enough, and nobody is asked anything. The strength is that of the other way: a tag that anybody can
read shows whom you pair with, and not who read it.

| | What happens |
|---|---|
| a block of the other device is there | it pairs as the block says or not at all, also when it only knows PINs or the block has nothing for the curve of the link |
| the other device has our block | it may pair while the board is connectable and not discoverable, without a question in every mode of `softbr_a2dp_set_pairing` |
| the other device says that it has our block, and none was given out | the pairing fails: the secret is then a random number that nobody knows |
| neither | as without all this |

A block is good for one pairing, also for one that failed; after a failure the device is refused until there is a new block
or the application takes the demand back. A link that breaks off before the outcome leaves the block as it was. The library
does the Bluetooth part: reading or writing an NFC tag (record type `application/vnd.bluetooth.ep.oob`) is up to the
application.

On two boards (2026-12-25, a C3 and a C6, each as the source; the blocks went over the serial consoles): 16 cases twice in
each of three runs, 96 in all, every one as it should be. A block for the source, for the sink, for both; with displays, with
a button; the board that gave it hidden; a wrong hash, a wrong secret and an outdated block on either side, all refused. The
third run was with Secure Connections, and every link that paired was encrypted with AES. A pairing took 0.6 to 0.95 s with
P-192 and 1.2 to 1.6 s with P-256; making a block 24 to 31 ms, and 184 to 196 ms where it is for both curves. Not yet tried:
an NFC tag, a phone.

## What a device has to prove (2026-12-25)

By default a link needs encryption and nothing else, so two devices of which one has no display and no keys pair without
anybody looking. `softbr_a2dp_set_security` asks for more: a pairing that was checked (level 3 of the specification), or
the same with Secure Connections (level 4). Which devices can do it shows early. The messages in which the two tell
each other what they have (display, keys, a block of data) are the first of a pairing, so a device that cannot is
refused there, before a key is made or anybody is asked. The refusal is `0x18` when it began the pairing, and `0x05`
when this board did. A PIN is never enough, as nobody knows how it was come by.

A stored key says nothing about how it was made, so each bond now remembers it: checked or not, and with which curve. A bond
that is worth less than the level counts as none, and the two pair again. The other way round, a key that is gone needs a
second look: a device that says it has lost the key may be another one with the same address. When this board makes the
connection to a device that was checked before, only another checked pairing replaces the bond, at any level.

The moment after a pairing needs care too: the key is there and the link is not encrypted yet, so anybody can speak up in
the name of the other device, to say that the key is lost or to ask for a new pairing. After a pairing that was checked no
other goes on that link without a check, and none at all while the key is being shown or encryption is starting. What
counts is how the two did pair: a block of data that the application passes on in the middle of a pairing without it does
not make that one a checked one (`softbr_a2dp_oob_accept` says that it has to wait).

**On the boards** (2026-12-26): a C3 and a C6 connected 300 times, 100 times each with the C3 connecting, the C6 connecting,
and the C3 connecting with Secure Connections on both. For every round each board was given at random what it is (no
display or keys, a question without a number, a display, a keyboard) and the level it asks for, and one time in five it
forgot its key. A model of the rules, written apart from the library, said what had to come of it. All 300 came out so: 43
paired with a check, 40 without one, 125 were refused, 92 went on with the stored key.

Such a refusal looks like a fault to whoever does not know of it: a board that once paired with a check and then runs a
program without display or keys does not get back in once the other has lost the key. The log therefore says what helps
(another pairing with a check, or `softbr_a2dp_forget`).

## Secure Connections (2026-12-25)

`SOFTBR_SECURE_CONNECTIONS`, off by default (Core Spec Vol 2 Part C 4.2.2, 4.2.5 and 4.2.7, Part H 7.7 and 9). With a
device that has it too, which both see from the features of pages 1 and 2:

- pairing uses the curve P-256 instead of P-192, with the same questions and the same six digits as above;
- authentication goes both ways in one exchange, and the peripheral shows first that it has the key;
- encryption is AES-CCM instead of E0. Every ACL packet with data carries four more bytes, a message integrity code (MIC),
  which shows when a packet was changed or comes from somebody else. After three packets with a wrong one the key is
  renewed, after a fourth with the same key the link ends;
- such a link is never without encryption: it cannot be switched off, only paused for a new key, and calls use eSCO only.
  From the moment one side starts encryption or pauses it, data without a MIC is dropped; only the link manager's messages
  that belong to the start are taken in clear;
- a link on which nothing with a MIC has come for 20 s is asked for a sign of life (`LMP_ping_req`) and ends after 30.

With all others everything stays as it was. The status says which one a link has (`secure`).

**A device that was paired with P-256** has to go on with it. Its key is not used for E0, neither when it says that it has
the old methods only nor when it starts encryption without any authentication; a pairing that it asks for on a link that
we opened is refused and our key stays.

**A central that remembers our features** from an earlier link asks for none, and shows none of its own. Which
authentication and which curve it means only its features tell, so the board asks for them on every link, and a request for
an authentication or a pairing that comes first waits for the answer.

**Limit of the peripheral MIC check.** The peripheral acknowledges a packet by its CRC in the radio interrupt, in the same
few microseconds as always. The MIC is checked later in the task (`br_slave.c`). A packet with a right CRC and a wrong MIC
is dropped and counts for the key refresh; it is not sent again. The central may take the acknowledgement as one for its
own packet, which is then lost. The counters of both sides stay in step: the next good packet is looked for one or more
numbers further on, up to three. Who can send at the right moment on the right channel can thus disturb the link, as with
a jammer, and not get anything into it.

**Which chip in which role.** Secure Connections works in both roles on the C6, C3 and S3, including builds with
`SOFTBR_INCOMING`. The four MIC bytes come off the time for the answer, and AES-CCM takes longer than E0, whose key stream
can be made before the packet comes:

- **C6 as peripheral**: answers while the packet is still being checked (`docs/hardware-hacks.md` 116).
- **C3 and S3 as peripheral**: the interrupt acknowledges by the CRC and the task checks the MIC afterwards (`br_slave.c`).
  The baseband's abort instant (`TIMGENCNTL`) stays at 165 us (5,070 answers pushed, 5,069 sent, 0 late, 0 lost; 150 us and
  less always stop the C3's controller with `sch_prog.c` 563 and 560, in both framings, because 150 us is the baseband's
  own pre-fetch). Room for longer answers therefore cannot come from moving the abort instant. Instead, on a radio with
  `rx_holds_next_slot` (C3 and S3), a 3-slot packet with a MIC carries 4 bytes less than without (`with_mic` in
  `br_engine.c`, up to 179 bytes for DH3 and 117 for DM3), so it lasts no longer and still leaves time for the next window
  (`docs/hardware-hacks.md` 117). Music from a C6 central into a C3 this way, two runs of 75 s: 3,447 and 4,825 packets,
  0 lost, bitpool 42.
- **C3 and S3 as central**: their longest 1-slot packets with a MIC needed a change in the radio port
  (`docs/hardware-hacks.md` 115).

**Address, packet lengths and offer rule.** A window takes as many bytes as the sync word's length byte says (see
"3-slot packets into the C6" and "3-slot packets from any central", below), and with a MIC a 1-slot packet needs 46 bytes
instead of 40 and a 3-slot packet needs 4 more bytes as well:

- **Derived address**: builds with `SOFTBR_WITH_SECURE_CONNECTIONS` derive their Classic address so that the long length
  byte (`LAP[21:14]`) is 202 or more (`DERIVED_LONG_MIN` in `br_hop.c`, 202..203 instead of 196..203). Switching the
  feature on or off therefore changes the board's Classic address, and devices paired before must pair again.
- **Random central addresses**: 95.5 % of random central addresses allow 3-slot packets without a MIC, and 89.2 % with
  one.
- **Offer rule** (`lmp_offer_secure` in `btc_host.cpp`): the library does not offer Secure Connections to a device that
  connects to it when 3-slot packets from that device's address fit without a MIC but not with one (95.5 % less 89.2 %,
  about one central in sixteen). It still offers them if the security level is `SOFTBR_A2DP_SECURITY_SECURE` or the
  stored key was made with P-256.
- **ESP32-C3 and S3 with `SOFTBR_INCOMING`** (`secure_as_peripheral` in `btc_host.cpp`, `br_answers_direct` in `br_hop.h`,
  `BTC_PERIPHERAL_SECURE_DIRECT`): offered only to a device whose sync word has a length byte of 40 to 66 at bits 40..47,
  about one in ten. The rule holds in both roles: a key made with P-256 is refused on a link without Secure Connections,
  so headphones paired that way while the board was the central could not reconnect by themselves. When the board is the
  central and the level is `SOFTBR_A2DP_SECURITY_SECURE` or the stored key was made with P-256, they are offered to every
  device, and a role switch is refused with those that the rule leaves out. The reason is the framing of the answers
  while the board is the peripheral. Only with such an address do the answers have the access address on sync word bits
  0..31. With any other central they carry the sync word in the payload and start 60 us earlier, so the window before them
  has to end at P + 391 us (1 slot) or P + 1641 us (3 slots). Without a MIC every packet is over by then. With one, a full
  DH1 ends at P + 398 us, a DM1 at P + 426 us and a full DH3 at P + 1654 us or later: they would be cut each time and
  never arrive.
  Seen on hardware before this rule, with that framing forced on a C3 (2026-12-26): the encrypted link came up three
  times in 45 s and ended each time, 5,607 of 5,667 packets were cut, and no music was played.

### On the boards

C3 and C6, the C3 as the central each time, a new key every 40 s instead of every 20 h in the first two (2026-12-25):

| | Length | Result |
|---|---|---|
| Music from the C3 to the C6 | 230 s | 10,592 packets sent, 0 lost, bitpool 28 throughout, 5 new keys without a break |
| Music from the C6 to the C3 | 227 s | 10,943 packets sent, 0 lost, bitpool 28 throughout, 5 new keys without a break |
| Pairing with P-256 and six digits, answers as in "Pairing with a yes" | 24 rounds | 24 as they should be; 2.0 to 2.4 s with both answers after 1 s |
| Calls next to music, the C3 as the gateway | 46 steps (second calls, hold, join, voice recognition, audio on and off) | all as they should be, mSBC; of 1,981 blocks of 20 ms heard on the two boards 6 broken and 9 silent, around the starts |
| Calls next to music, the C3 as the headset | the same | the same; of 2,436 blocks 14 broken and 13 silent |
| Calls alone, the C3 as the gateway, then as the headset | 19 steps each | all as they should be |

The curve, the key functions and AES-CCM were checked against another library (`p4_bt_classic/test/host/secure_vectors.py`)
and FIPS 197, and the link in the simulator (`sim_duplex --aes`, 96 runs with loss and drift, and `sim_duplex --aes
--c3-periph` for the C3 as the peripheral). What neither those tests nor
two boards with the same library can show is a mistake in how we read the specification, in the order of the bytes of the
IV, for example. No phone and no headphones of another make have been tried.

## Sniff mode (2026-12-24)

An idle link of 0.2.0 kept both radios busy: the peripheral listened in every slot of the central, and a phone or a pair
of headphones that asked for Sniff mode was refused. In Sniff mode (Core Spec Vol 2 Part B 8.7, Part C 4.5.3) the two
meet at anchor points only, one slot pair every 500 ms for example. Between them the C6 and the C3 have nothing to do.

- **Asked by the other device**: taken, at any time but during music, a call and the setup of a link. The interval has to
  leave room for six meetings within the supervision timeout; a longer or shorter one is answered with ours.
- **Asked by us**: off until `softbr_a2dp_set_sniff(after_ms, interval_ms)`; then after that much time without a word.
  A refusal is taken for 10 s, then 20, 40 and so on; one that says "unsupported" for good.
- **Left** before music starts, before a call's slots are put on the link (a request of ours for them waits until then;
  one of the other device is answered and Sniff mode left at once), before a role switch of ours and a disconnection,
  when a new supervision timeout leaves no room for the interval, and when more than two frames go out within half a
  second. A volume or a key waits for the next meeting; a conversation does not.

What a key or a volume costs in Sniff mode is up to one interval of delay each way.

Between the C6 and the C3, each as the source and the central once (2026-12-24): 20 of 20 links went into Sniff mode when
they should, asked for by the source in twelve and by the sink in eight, and stayed in it for 10 s. Then three things,
each begun in Sniff mode at a random moment between two meetings:

| Interval | Music, from the call to streaming | A volume, and a key pressed in answer | Disconnected after |
|---|---|---|---|
| 20 ms | 42 and 98 ms | 47 and 79 ms | 58 and 104 ms |
| 100 ms | 86 and 117 ms | 170 and 222 ms | 56 and 104 ms |
| 250 ms | 58 to 317 ms | 292 to 463 ms | 57 to 305 ms |
| 500 ms | 78 to 441 ms | 601 to 977 ms | 207 to 355 ms |
| 800 ms | 110 to 874 ms | 1.4 to 1.6 s | 508 to 809 ms |

No media packet was dropped or lost in the 5 s of music in each. With `examples/voice_bench` (`z 1500 500`) calls began in
Sniff mode as well, with either board as the gateway: the ring is heard after 0.3 to 0.4 s, sound is up 0.4 to 0.9 s after
one side asks for voice recognition, and Sniff mode is back 1 to 2 s after the call.

The simulator runs both sides through 1,200 links of 12 to 1344 slots with windows of 1 to 100 slots, up to 10 % loss
and clocks that are 250 ppm apart (`sim_duplex --sniff`). Every packet of the central begins in a slot in which the
peripheral listens, by the rules of the specification written down a second time in the test; an idle link meets once
an interval, and five lost meetings in a row do not end it.

How much current this saves was not measured, and no phone or headphones have asked our boards for it yet.
`SOFTBR_SNIFF` off leaves it out: requests are refused as before.

## Open

- The C3 as peripheral hears at most every fourth slot of the central (one exchange armed at a time): 1-slot packets from it top out near 86 kbit/s of DH1 payload ("The ESP32-C3 as peripheral").
- The S3 as peripheral: built, not run.
- The C6 with a central whose sync word has no long enough byte at any offset (4.6 % of LAPs): held to 1-slot packets.
- The central's RX after it allowed 3-slot packets is long for every answer, short ones included, so it misses a
  central slot after each NULL. With the next packet prebuilt a streaming peripheral sends no NULLs, so this costs
  little while streaming; an idle link loses about 1.2 ms per POLL.
- Sniff mode with a device of another make, and what it saves (see "Sniff mode"); sniff subrating.
- Role switch with a radio of another make (see "Role switch": done between our own engines only).

## The end of a link (2026-12-23)

On 2026-12-23 the end of a link was checked with a C3 central that a hidden C6 peripheral refused to pair with (0x18):
before `LMP_detach` was sent, the C6 kept each refused link for its supervision timeout (5 s, reason 0x08); with it, the
C6 heard the end of all of them about 0.15 s after the link opened (reason 0x13).

A central that ignores the refusal and just stays was tried too (a C3 with its host changed for the test): the C6 ended
the link after 45 s each time (`btc_lmp_link_useless`), and the C3 heard that at once (0x13).

## A sink's own page and a source that pages it (2026-12-22)

A sink (`softbr_a2dp_sink_connect_last` at start, as in `examples/a2dp_sink`) pages the source it used last while it
is connectable. Two things were seen on the bench (C6 sink, C3 source that pages it):

- **The link "dropped 15 s after start"** (row A after the voice2 merge, and v2-a1): the C6 heard the C3 for about
  0.5 s of a new link and then nothing, ended it by supervision timeout 5 s later (0x08), and the C3 connected again
  within 25 to 75 ms, its log showing one continuous stream. With the engines' state logged every 200 ms on both
  boards: the central of the first link was a C3 that had been reset under it. The bench scripts boot the C3 three
  times after flashing it (esptool's reset, then the 2 s check of `flash.sh`, then the logger: opening the C3's USB
  serial port resets the chip every time, `rst:0x15`). An instance that paged the C6 in its first second or two was
  gone a second later. The C6 held the dead link for its supervision timeout (5 s, as any device does), and the
  instance that is logged (the third) paged it all that time and got in as soon as it scanned again. Nothing of this is
  in the host or the engine. No timer of the outgoing attempt is left over (`connect_internal` returns at the link's
  loss), and with the C3 booted once (flashed without a reset, started by the one port opened for its log) the same
  sequence gives one link (below). The "15 s" was the C3's flashing time.
- **A source that pages the sink while the sink pages** was kept out until the sink's attempt ended. The engine does
  not scan while it pages, and three pages of 5.5 s follow each other at once, so a phone that connects to a sink in
  its first 16.5 s waits for that (rows with the source paging from its start: its link came at 16.9 s every time).
  `connect_internal` now leaves 5.2 s between two pages while connectable (the four subtrains of our own pager at R1,
  1.28 s each; twice both trains of a pager of the Core Spec). A link a device opens to us in that time, or before the
  attempt, ends the attempt with `ESP_ERR_INVALID_STATE` and stays: the attempt never closes a link it did not open (it
  used to close one that was up and page). This holds for any device that pages us; it is the host's rule, not a trick
  with our own addresses. A first try with 1.6 s was too short: the C3's page was answered at the end of each window
  (page heard 3, FHS 1) and the next page cut its FHS. In `sim_duplex` the other side's pages got in 1.64 to 2.12 s
  into the window (its subtrain had to come round). The cost: a sink whose source does not answer gives up after 27 s
  instead of 16.5 s.

Tests: `sim_duplex` (every default run, "pages in vain, then node 0 pages it"). A node that scans pages a node that
does not answer (page timeout), pages it again and is answered, and the other side is gone at once (0x08 on both after
5.2 s). Both then page each other, the first one's page ends, and the other's pages get it in the window (1.64 to 2.12
s in 8 runs). The link stays, with frames both ways, until 30 s after the failed attempt began (past its three pages
and its 12 s of setup). The host's attempt (`connect_internal`) runs on the boards only (FreeRTOS, the HCI transport):
checked on hardware (180 s each, C6 sink and C3 tone source, the C3 booted once):

- f1 (1.6 s windows, the C3 first on an idle image so the sink's pages go unanswered): the C3 paged from 9.2 s; its
  ID was answered in the second window at its end and the next page cut the FHS (page heard 3, answered 3, FHS 1);
  it got in 0.27 s after the sink's third page, at 20.5 s. Then one link to the end: 10 361 packets sent, 0 dropped,
  0 underruns, 0 breaks (72 losses on the USB side), the C3 booted once.
- i1 and i2, on the branch with both review fixes merged (5.2 s windows). In i1 the C3 was first on an idle image (the
  sink's page unanswered, the C3 in at 9.2 s, the attempt ended with "that link stays"). In i2 the C3 was first on a
  sink image that answers the sink's page (that link ended with 0x08 at 7.3 s when the C3 was flashed, the C3 in at
  9.1 s). Both: one link to the end, 10 361 packets sent, 0 dropped, 0 underruns, 0 breaks (89 and 92 losses on the
  USB side); i2 is the case that had the restart at 16.9 s before.
- The earlier rows with the bench's three boots of the C3 (r3, r4, and row A of the integration branch's first check):
  every one had the restart above, 5.5 s after the first link opened.

## First audio into a C6 sink (2026-12-16)

`examples/a2dp_tone` on an ESP32-C3 (source, central) to `examples/a2dp_sink` on an ESP32-C6 (sink, peripheral, I2S
out), one run of 150 s: paged and answered at the first ID, set up and streaming in 0.35 s, no disconnect in 130 s.
The C6 heard 34,498 packets of the central and answered all of them (no late, no skipped answers, arrival within 2 us
of the expected time, 18 us at most from the END interrupt to an armed answer).

The sound is broken up, because the link is too slow with 1-slot packets only: about 265 exchanges a second of 27
bytes are 57 kbit/s, and SBC at the lowest bitpool the rate control goes to (10) needs about 80. The source dropped
1,741 of 3,714 media packets before sending them. The C6 needs 3-slot packets from the central for this direction.

On the way: the C6 port did not hand HCI_Write_Class_Of_Device to the engine, so `softbr_a2dp_sink_set_scan` failed and
the sink never listened (the source role sets no class and was not affected).

## 3-slot packets into the C6 (2026-12-16)

The C6 receives to the end of the length byte that follows the first byte after the 32 correlated bits, and LAP bit n
is sync word bit 34 + n. So:

- With the access address on sync word bits 0..31 the length byte is bits 40..47 = LAP[13:6], 46 for our addresses: a
  full 1-slot packet.
- With it on bits 8..39 (one byte on) the length byte is bits 48..55 = LAP[21:14]. A DH3 or DM3 has 196 bytes after
  it (1618 bits from the sync word less the 56 up to that byte). The stamp comes 8 us later, at P + 48, and the
  reception ends at P + 89 + 8 L2.
- The answer after a 3-slot packet is due at P + 1875; its TX item starts (word 2) at P + 1774, and the TX-ready bit
  must be set before that. L2 = 196 to 203 ends the reception at P + 1657 to P + 1713, which leaves 61 to 117 us. 211
  would end at P + 1777, too late: so the range is 3 bits, not 4.
- `br_derive_c6_bdaddr` now sets both: LAP[13:6] = 46 and LAP[21:14] = 196..203 (202..203 in builds with
  `SOFTBR_WITH_SECURE_CONNECTIONS`), with both 32-bit windows passing the
  BLE access address rules (1295 of the 2048 choices of the other 11 LAP bits do), the inquiry LAPs left out (their
  LAP[21:14] is 122). The other LAP bits come from a hash of the whole MAC. Every board's address changes with this,
  so bonds made before are void: pair again. An ESP32-C3 central uses the same second length for 3-slot packets of
  its peripherals: see "3-slot packets into the C3" below.

How the port uses it (`c6/main/br_c6_radio.c`; `docs/hardware-hacks.md` 12, 74 to 78):

- A window for 3-slot packets (the engine's `max_len` above a 1-slot packet) takes the access address one byte on,
  when the central's LAP has such a length (`br_lap_takes_3slot`; `br_radio_rx_req_t.sync_word` carries the whole
  sync word). The bytes go back to the engine in the framing of bits 0..31 (`br_long_window_frame`).
- The END interrupt sets the answer's TX-ready bit from the header alone (`br_engine_peek`, 4 to 10 us), then lets
  `br_engine_pick_reply` pick the packet and its ARQN (up to 50 us for a DH3: the bytes can still change then).
- A 1-slot packet in such a window is answered from a hardware timer 385 us after the packet's expected start, which
  reads the bytes as they land (`early_look`); the engine keeps long windows while the radio can do that
  (`br_radio_caps_t.answers_early`).
- An answer item that is not needed after a long window is retired at once: left waiting for its time it sat in the
  next window, and the controller asserted.
- The host lets a central send 3-slot packets only when its LAP allows it (`BTC_PERIPHERAL_RX_BY_LAP` in the C6
  port's `PORT_DEFS`).
- The E0 key stream for the next window (192 bytes) took 445 us and now 237 (`br_crypto.c`, `e0_run`).

Results, `examples/a2dp_tone` on an ESP32-C3 (source, central) to `examples/a2dp_sink` on an ESP32-C6 (sink,
peripheral), both with the new addresses and no bonds before:

| | 10 minute run | After the tone fix, 280 s |
|---|---|---|
| Streaming | 620 s, no disconnect | 280 s, no disconnect |
| Media packets sent / dropped at the source | 35 627 / 0 | 16 104 / 0 |
| Packets at the sink / lost / buffer underruns | 35 628 / 0 / 0 | 16 074 / 0 / 0 |
| PCM underruns at the source | 3 478 (5.6 a second, the example's fault, below) | 0 |
| Bitpool | 34 from the first status line on | 34 |
| Central packets heard, of them 3-slot | 107 114, 106 940 (99.8 %) | 48 351, 48 229 |
| Answered | 107 113 (106 940 after 3-slot ones), 1 late | 48 350, 1 late |
| Longest END interrupt: 1-slot / 3-slot / early look | 22 / 50 / 31 us | 21 / 50 / 32 us |

Throughput: 57.5 media packets a second of 6 SBC frames (81 bytes at bitpool 34), 503 bytes each in three DH3: 223
kbit/s of SBC, 231 kbit/s at L2CAP, against 57 kbit/s with 1-slot packets before (and 1 741 of 3 714 media packets
dropped). The answers after 3-slot packets started 1875 + 0.06 us after the start of the DH3 (sd 0.85 us, -1.3 to
+1.7 us, 20 answers, 20 within 10 us). A capture is 1 ms, shorter than a DH3, so this is timed from the DH3's frame
end in the sniffer's envelope (`tools/br_sniff.py --save`), with the edge detector calibrated on the C6's own NULL
answers (sync word to frame end, 189 of them).

The source's PCM underruns were not the link's: `a2dp_tone` computed `sinf()` per sample, in software floating point on
the ESP32-C3, and did not keep its PCM buffer full beside the encoder and the link. It now takes a table (54 ms of
every 5 s), and the counter stands at 0.

Not done: a central with another LAP (a phone) gets no 3-slot packets yet. Another shift of the window can give such a
LAP a long enough length byte (for a random LAP, each of the shifts 1 to 16 does with a chance of about 3 %), but
shifts that are not whole bytes need the bits moved back into the engine's framing.

### Items refused while the C6 pages

The C6 as the central refuses about 2 640 of its own items in 16.5 s of paging ("items refused"). It was so before the
peripheral work: the same image from before it refused 2 641, this branch 2 641, in three pages
of 5.5 s each of an address that does not answer. All of them are page ID TX items, refused by the scheduler although
they were 1.1 ms ahead, one for every speculative FHS (2 641 of those). The FHS's ack window asks for 220 us, but the
adapter makes every RX item that does not say `allow_short` 500 us long (`BR_RX_MIN_US`), so the window reaches into
the next page ID's TX item and the scheduler refuses that. It costs one frame of the page train for every speculative
FHS: of 800 frames a second, 160 carry an FHS and 160 are lost this way, leaving 480 page IDs a second. Paging works
all the same (it connected every device tried before), but slower than it could. `allow_short` on that window would
end it, at the risk entry 15 of `docs/hardware-hacks.md` describes; it was not changed, because no device that pages
can be tried on this bench.

## 3-slot packets into the C3 (2026-12-18)

The other direction: an ESP32-C6 source as the peripheral (`examples/a2dp_tone -DA2DP_TONE_SCAN=1`, which now streams
to a sink that connects to it) and an ESP32-C3 sink as the central (`examples/a2dp_sink -DA2DP_SINK_USB=1`, paging it).
The C3 sent `LMP_max_slot 1` before, so its peripherals sent 1-slot packets: too little for audio.

Within a connection both directions use the central's access code, so the address trick works for the C3 as central
whatever the peripheral is: a phone, a headset or one of our boards. Nothing in this depends on the peripheral's
address. (The C3 as peripheral, which would receive with the central's access code, is not done.)

- A window for an answer that may be 3 slots long correlates sync word bits 8..39 of our own sync word; the length
  byte is then `LAP[21:14]`, 196..203 (`docs/hardware-hacks.md` 79). The engine asks for such windows only while the
  peripheral sends multi-slot packets (`BR_RX_LONG_HOLD_US`, 100 ms after the last one), as they hold the receiver to
  the end of a 3-slot packet whatever comes. While the central has packets of its own waiting, one short answer ends that
  (`docs/optimisations.md` 14).
- The host lets the peripheral send 3 slots when the C3's own LAP has such a length (`BTC_CENTRAL_RX_BY_LAP` in the
  rwbt port): the controller first (`BR_VS_SET_RX_SLOTS`), then `LMP_max_slot 3`; the peripheral's
  `LMP_max_slot_req` for 3 is accepted.
- What it took to make it fast enough (first try: 120 exchanges a second, the source went down to bitpool 10 and
  dropped packets, 109 lost at the sink):
  - a format-29 item does not end with its packet: it is now aborted at the receive interrupt, and its search window is
    short (`docs/hardware-hacks.md` 80, `docs/re/c3-slave-timing.md` 9);
  - the arbiter's lead 872 us instead of 1587 (`rwip_prog_delay` 1, entry 81);
  - the central's key stream for the answer is made while the pair is on the air, so a DH3 is only XORed when it comes;
  - the central polls on for 50 ms after the peripheral's last data (`BR_PEER_DATA_HOLD_US`, before 10 ms): a media
    packet every 17 to 41 ms waited for the next POLL, and the source's rate control took that for a full link;
  - the C6 as peripheral built its answers with one key stream each and missed 4 in 10 of the central's packets; one key
    stream for the slot now (`br_slave.c`);
  - the C6 kept a 3-slot answer item that was not used after a 1-slot window, the window for the next central slot was
    refused, and it heard every second central slot only: stalls of half a second and more until the halves matched.
    Such an item is retired at once now, as after long windows (`br_c6_radio.c`, `reply_on_end`).

Results, 120 s (run m1h) and 300 s (run m1i), the C6 at about 30 cm:

| | 120 s | 300 s |
|---|---|---|
| Media packets sent / dropped at the source | 5 964 / 0 | 14 823 / 0 |
| Bitpool (44.1 kHz joint stereo) | 28 from the second status line on (35 at the start) | 28 from the second status line on |
| Packets at the sink / lost / buffer underruns | 5 952 / 0 / 0 | 14 634 / 0 / 0 (at 298 s) |
| Exchanges (C3 pairs) / answers heard / 3-slot | 24 153 / 24 129 / 23 984 | 59 420 / 59 405 / 59 258 |
| CRC errors at the C3 | 2 | 1 |
| Next master packet after the answer | 7 slots in 23 879 of 23 928 (8-slot exchanges) | 7 slots in 59 215 of 59 266 |
| Recorded tone (`tools/tone_check.py`) | 440.012 Hz, 0 breaks | 440.002 Hz, 0 breaks |

The recordings have breaks only where the capture lost blocks between the board and the computer (122 of 20 550 in 120
s, 220 of 51 460 in 300 s; `sink_capture.py --marks`, `tone_check.py --marks`). The board's USB writer gives a block up
when its buffer is full, a limit of the recording path, not of the link (the sink's own counters show no loss and no
underrun). The silence the capture puts in their place also keeps the SINAD that `tone_check.py` prints at about 25 dB.

Times on the C3, from the slot boundary of the answer: a 3-slot packet is in 1 724 us after it (max 1 728), the item
over 34 us later; from that interrupt to the next pair handed to the radio 705 us on average. An exchange with a
3-slot answer takes 8 slots (5 ms): 7 slots from the answer slot to the next central packet. That is about 290
kbit/s of DH3 payload at most; the rate control settled at bitpool 28 (about 200 kbit/s of SBC).

Not run on the ESP32-S3 (it shares the port and builds without warnings).


## Both directions after the C3 merge (2026-12-18)

A regression run of the C3-to-C6 direction on the merged code: the C3 (`a2dp_tone`, central) streamed to the C6
(`a2dp_sink` with PCM over USB, peripheral) for 240 s, 13,806 media packets, none dropped, bitpool 34, no source
underruns. The C6 answered 40,937 of 40,938 central packets (40,861 of them 3-slot), one late. The recorded tone:
440.03 Hz, no breaks apart from 98 blocks lost on the USB path to the computer (`tools/tone_check.py --marks`).

## A peripheral for any central (probes, 2026-12-19)

The address trick needs the central's sync word to carry the right length bytes, which only our own boards do. The
probes asked whether either chip can receive a set number of bytes whatever the sync word says
(`docs/re/c3-slave-timing.md` 10, `docs/re/c6-slave-timing.md` "P9 and P10"):

| | ESP32-C3 (RivieraWaves) | ESP32-C6 |
|---|---|---|
| A limit below the length byte | gives up at the length byte (RXMAXBUF, global maximum length, RXMAXBUF 0) | gives up at the length byte (P13) |
| A maximum receive time | RXMAXTIME has no effect | none found |
| Changing the limit during the reception | no effect (read at the item's start) | no effect expected (P13b not run) |
| Fixed length, no length field | none found | nRF52-style PCNF exists and reads back, but that face receives nothing without the PHY test library's setup |
| Ending a reception mid-packet | no: an abort waits for the packet's end | yes: restarting the timeline at the answer item |
| Bytes in memory while receiving | yes, 8 us a byte | yes (P11) |
| Access address on other bits of the sync word | every offset 0..20 locks, bytes moved back decode | bits 4..35 and 8..39 seen to lock |

So neither chip has a set-length receive. What both have is a choice: the length of a reception is the sync word byte
that follows the correlated 32 bits, and the access address can sit at any of 21 offsets of the central's sync word. A
phone's or computer's LAP is fixed for its link, so the offsets and their lengths can be worked out once when it
connects.

Recommendation:

- **ESP32-C6 first.** Generalise its long window: take any offset k (0..20) whose length byte is at least 197 (a full
  3-slot packet), move the bytes back by k bits (the C3 probe's `reframe_bits`, made byte-wise), answer 1-slot packets
  by the early look as now, and cut a 3-slot packet's reception at its real end, known from its header, when the
  length byte is larger than 203. For a random LAP such an offset exists with a chance of roughly 99 % (59 of 256
  values, 21 offsets, not independent). A central without one is held to 1-slot packets as today. Probes still to run:
  the correlator on every offset on the C6 (as on the C3), and the timeline restart cutting a 3-slot reception.
- **ESP32-C3 only for 1-slot packets, if at all.** It cannot end a reception early, and the answer's prefetch (150 us
  before it) must find the reception over. For a 1-slot window that leaves a length byte from about 10 to 39, which a
  random central has at some offset with a chance of about 93 %, enough for POLL, NULL and short DM1 packets but not a
  full DH1 (40 bytes). 3-slot packets do not fit even with our own addresses unless the prefetch can be shortened
  (probe P1). The answer has to be queued before the window ends and chosen after it (probes P2 and P3). Worth it only
  if a C3 peripheral is needed; the C6 is the better peripheral.
- The direct (nRF52-style) path on the C6 is not worth more work unless the PHY test library's clock and synthesizer
  setup can be done without disturbing the controller.

## 3-slot packets from any central (2026-12-19)

The recommendation above, built for the C6 (`docs/hardware-hacks.md` 82):

- At link time the central's sync word decides two offsets of the access address (`br_pick_offsets`, `br_hop.c`): for
  windows for 3-slot packets one whose length byte is at least 196, for 1-slot windows one with 40 to 50. Offset 8 and
  offset 0 come first, so our own addresses are received exactly as before.
- The bytes go back into the engine's framing byte by byte (`br_frame_from_offset`); offsets above 16 take the trailer
  bits into the length byte (`br_offset_len`).
- A 1-slot window whose length runs past the answer is ended by the early look, now for any kind of window (an FHS too).
- A 3-slot window whose length runs past the answer (above 203) gets its answer's TX-ready bit from the header at the
  early look; a timer when the packet is over lets the engine pick the packet, and the baseband ends the reception at
  the answer item (the cut; restarting the timeline there was too late).
- LMP: the peripheral accepts 3 slots whenever such an offset exists (`BTC_PERIPHERAL_RX_BY_LAP`, now with
  `br_pick_offsets`), 1 slot otherwise. The C3 as central uses the same choice for its own windows (any length of at
  least 196: nothing follows at a set time).

Share of centrals, counted over all 2^24 LAPs (`make lap-share` in `host/`): 95.44 % get 3-slot packets, 45.66 % of all
through the cut; offset 8 is the choice for 6.1 %. Every LAP has a 1-slot offset that takes a whole DH1, 61.03 % with
the early look. 18 % of the long offsets break the BLE access address rules (taken when nothing else fits); the C3 and
the C6 locked on every offset tried, but none of those was checked against the rules.

Results with a central whose address is not one of ours (an ESP32-C3 built with `-DSOFTBR_TEST_LAP=0x034BA9`: length 46
at offset 0, none of our long bytes at offset 8; the C6 chose offset 4, length 210, so every 3-slot packet went through
the cut), 300 s each:

| | C3 source to C6 sink (run f1) | C6 source to C3 sink (run g1) |
|---|---|---|
| Media packets sent / dropped at the source | 17 252 / 0 | 14 823 / 0 |
| Bitpool | 34 throughout | 28 throughout (the C6 source's usual) |
| Packets at the sink / lost / underruns | 17 217 / 0 / 0 | 14 620 / 0 / 0 (at 298 s) |
| 3-slot packets of the central at the C6 / answered | 51 644 / 51 644 (by the cut), 1 late | the C3 central's windows at offset 4 (length 210): 59 213 packets, in 1 854 us after the slot (with the bytes moved back), the next packet 7 slots after the answer in 59 094 of 59 144 |
| Recorded tone | 440.043 Hz, 0 breaks (280 blocks lost on the way to the computer) | 440.003 Hz, 0 breaks (292 blocks lost on the way to the computer) |

Also run: every offset 0..20 forced on the C6 (`docs/re/c6-slave-timing.md` "Offsets"), `sim_duplex --c6 --foreign` with
four pairs of random LAPs and `--c3 --foreign`.

Not done: a real phone or computer as central (none on the bench); the C3 as peripheral (not recommended).


## Role switch (2026-12-19)

When a phone or a computer opens a link to a board, the board is its peripheral and receives with the phone's access
code: 3-slot packets only through an offset of that sync word, the cut, or not at all ("3-slot packets from any
central"). As the central the board receives with its own access code, whose length bytes it chose. So the board can
now ask to become the central, and answers a peer that asks it to switch (Core Spec Vol 2 Part B 8.6.5, Part C 4.4).

### The procedure

- LMP (`btc_lmp.cpp`): the peripheral sends LMP_slot_offset and then LMP_switch_req, or the central sends LMP_switch_req
  and the peripheral answers LMP_slot_offset and LMP_accepted. The controller builds both PDUs, as they carry its clock
  (`BR_VS_SLOT_OFFSET`, `BR_VS_SWITCH_REQ`: the instant 320 slots ahead, as for LMP_set_afh). Once agreed, both hosts arm
  the switch (`BR_VS_ROLE_SWITCH`), and each controller reports the end with HCI_Role_Change (status 0, or 0x35 Role
  Switch Failed and the roles as before).
- Old traffic stops 6 slots before the instant (a 3-slot packet and a 3-slot answer).
- TDD switch: the new central sends an FHS in its own slots, which start the slot offset after the old central's (it
  puts its clock on exactly the offset it sent, so the drift since LMP_slot_offset does not count). It sends on the
  old piconet's channel for the old central slot it starts in, with the old access code and whitening and the old
  central's UAP. Header LT_ADDR: its own old one; payload: its address, its clock, LT_ADDR 1 for the new peripheral.
- The new peripheral listens there each slot (window of +-50 us), answers the FHS with an ID 625 us after it (old access
  code; the channel of the slot after, or the same one under AFH), and goes to the new piconet as after a page.
- The new central, once it has the ID, polls on the new piconet (its access code and hop sequence, no AFH) until the new
  peripheral answers; the new peripheral is through at the first packet of the new central.
- Each of the two phases ends after newconnectionTO (32 slots) without progress; both sides then go back to the old
  piconet, its timing, roles, LT_ADDR and AFH map. An ID that is lost fails the switch this way (both sides time out),
  as the spec has it; the host asks once more.
- The baseband's sequence numbers and the packet in flight are kept on both sides: nothing is lost or delivered twice.
  Both directions start at one slot again (Part C 4.1.10); the hosts ask for three as after a setup.
- AFH: off on the new piconet; the new central sends its own map (`btc_host.cpp`, as after a setup).
- Encryption has to be off for the switch. With a peer that has the feature the side that wants to switch pauses it
  (Part C 4.2.5.5): LMP_pause_encryption_req of either side, which the peripheral answers with its own, then the central's
  LMP_stop_encryption_req (`BR_VS_STOP_ENC_LMP`, sent encrypted; its acknowledgement turns E0 off both ways). With others it
  is stopped, by LMP_encryption_mode_req for no encryption and the same LMP_stop_encryption_req. After the switch, or a
  failed one, the side that asked brings it back: LMP_start_encryption_req with a new EN_RAND as the central,
  LMP_resume_encryption_req as the peripheral, or mode, key size and start after a stop (Kc' changes, the link key and the
  ACO stay). The same without a switch makes a new key before the cipher's clock comes round (4.2.5.8).
- From the request until encryption is on again the engine keeps the host's ACL data back (`enc_hold`), so that nothing
  that would have been encrypted goes out in clear; with the stop, frames that waited did go out in clear before. A call
  goes on during a pause, but with silent packets as long as they are in clear.
- The peripheral tries a packet that fails under the new state with the old one until the central
  has sent one in the new state, for start (as before) and now for stop: the central sends LMP_stop_encryption_req again
  encrypted when our acknowledgement is lost.
- Our reading of the spec, where we had to pick: which old channel the FHS goes on (the old central slot it starts
  in), its whitening (that slot's clock) and HEC/CRC (the old central's UAP). Between our own engines this is
  consistent; against a controller of another make it is not tested.

Policy (`btc_host.cpp`, port.cmake): `BTC_ROLE_SWITCH` is 0 by default on every port (feature bit clear,
LMP_switch_req refused with 0x21, as before). `-DSOFTBR_ROLE_SWITCH=1` turns it on for the C6 (the feature bits for
slot offset and role switch are set, LMP_switch_req is accepted). As the peripheral of a link a central
opened, the board asks to become the central when its radio receives better so: it takes 3-slot packets as the central
(`BTC_CENTRAL_RX_BY_LAP` and its own sync word) and the central's sync word gives them only through the cut or not at
all. `-DSOFTBR_ROLE_SWITCH_ASK=0` never asks, `=2` always does. It asks once the LMP setup is through, only if the
peer's features say it can switch, and at most twice per link. As the central it does not ask.

Both ports take 3-slot packets as the central (the C6 since 2026-12-25, `docs/hardware-hacks.md` 111), so with `ASK=1`
they ask where the central's address keeps them to 1-slot packets as the peripheral, about one address in twenty. The
switch stays off by default because it has not completed against a radio of another make yet: a headset that asks to become
the central would move a link that runs well to the board's peripheral side, where it hears about 80 % of the central's
POLLs (above). Built with `-DSOFTBR_ROLE_SWITCH=1` the board accepts a peer's request as well.

The ESP32-C3 and S3 (rwbt port) keep the old refusal by default (0x21, feature bit 0). Until 2026-12-22 the port had no
peripheral role, and its controller refused `BR_VS_ROLE_SWITCH` at once (HCI_Role_Change 0x11, after which that link
refused LMP_switch_req with 0x21, and the peer fell back after newconnectionTO with 0x35). It has one now ("The
ESP32-C3 as peripheral"), and the switch's own windows go through the same path (the new peripheral's FHS window is an
FHS window of `schedule_rx_reply`), so built with `-DSOFTBR_ROLE_SWITCH=1` the C3's controller no longer refuses. Any
refusal of `BR_VS_ROLE_SWITCH` is reported the same way, so the LMP never waits for a switch that is not coming.

First switch on hardware (2026-12-22, run rs1): the C3 (`a2dp_tone`, central, `-DSOFTBR_ROLE_SWITCH=1`) streaming to the
C6 (`a2dp_sink`, `-DSOFTBR_ROLE_SWITCH=1 -DSOFTBR_ROLE_SWITCH_ASK=2`). The C6 asked 0.4 s into the stream; the first
switch failed (0x35 on both sides, the old link went on), the second, 0.5 s later, went through: HCI_Role_Change 0x00 on
both, the C6 the central and the C3 the peripheral. Within a second of that the C3's ROM ring stalled (`sch_prog.c`
563, 560, interrupt watchdog) and the C3 restarted. The same stop came up on every link whose central allows the C3 3-slot
answers and was found there: the window after such an answer started 5 us too soon (`docs/hardware-hacks.md` 112).

### Simulator

`sim_duplex --switch`: node 1 pages node 0, then runs five cases. In (a) the peripheral asks and becomes the central;
in (b) the central asks and the peripheral accepts. In (c) the responder goes deaf once the switch is agreed, and the
new peripheral goes deaf once it has taken the FHS (both sides return to the old piconet each time, which goes on). In
(d) encryption is on, a pause and a stop are refused, encryption is stopped by the central, the switch runs, and
encryption is started again by the new central, with frames that wait meanwhile and arrive encrypted afterwards. In (e)
AFH is on 40 channels, the switch runs on them, then the new central's map of 26 channels takes over. Streams both ways
in 1-slot and 3-slot packets after each step. `--switch-no-reply`: (f) the central has no peripheral role (as the C3);
the peripheral asks, the central's controller refuses (0x11), the peripheral's FHS go unanswered and it falls back
(0x35). The simulator's `--c6` receiver is the peripheral's; as the central either node takes 3-slot packets, as both
chips do.

| | Result |
|---|---|
| Switch, from the request to both HCI_Role_Change | 0.20 s (the instant is 200 ms ahead), FHS taken in the first slot |
| After (a) and (b), 1-slot / 3-slot both ways | 153 / 452 to 463 kbit/s, as before the switch |
| (c) | both back with 0x35, the old link streams on (425 to 456 kbit/s) |
| (d), (e) | encrypted, and under the new central's AFH map, 3-slot both ways at 454 to 458 kbit/s |
| (f), 3 % loss, 30 ppm | 0x11 and 0x35, 16 FHS sent, the old link streams on (436 kbit/s in 3-slot packets) |
| Also | 5 % loss and 40 ppm, the C6's and the C3's receivers, random LAPs, clocks crossing 2^31 and 2^32 us, 107 us turnaround |
| Sweep of 80 seeds (0 to 6 % loss, 0 to 50 ppm, three receivers) | no failure; 9 of 320 switches needed a second try |

`host/Makefile` runs six of these. The LMP side has its own host test (`test_lmp_role_switch`). It covers a switch asked
by either side, encryption paused and resumed or stopped and started again, refusal by a peer that cannot, and a failed
switch with encryption back and a second request. It also tests two requests at once (where the central's wins with
0x23) and a central whose controller cannot (0x11): the peripheral's second request is refused with 0x21 and encryption
comes back each time.

### Hardware (C3 source, C6 sink)

In runs R1 to R3 the C6 was the one radio on the bench that could be a peripheral, so no switch could go through: the new
peripheral would have had to be the C3. What they show is the C6's half of a switch and the way both sides come back from
one that cannot happen. With the C3's peripheral role, switches complete: R4 to R7 below. In each of R1 to R3 the C3
pages the C6 with a LAP that is not one of ours (`-DSOFTBR_TEST_LAP`), streams the test tone for 300 s, and the C6 sends
what it decodes over USB to the bench computer (`tools/sink_capture.py`, `tools/tone_check.py`).

| Run | C3 | C6 | What happened | Audio |
|---|---|---|---|---|
| R1 | as shipped (no role switch bit) | role switch on, `ASK=1` (the C6 default then) | the C6 does not ask: the C3's features have no role switch, and the C6 port does not ask anyway | 17252 frames sent, 0 dropped; 17224 packets at the C6, 0 lost, 0 underruns |
| R2 | `-DSOFTBR_ROLE_SWITCH=1` | `-DSOFTBR_ROLE_SWITCH_ASK=2` | the C6 asks, encryption stops, the C3 agrees, the C6 sends 8 FHS and goes back after newconnectionTO. Neither host heard HCI_Role_Change, which the host's event filter dropped (fixed after this run), so encryption stayed off | 17252 sent, 0 dropped; 17211 packets, 0 lost, 0 underruns |
| R3 | the same, with the fix | the same, with the fix | 20.11 s: the C6 asks; the C3's controller refuses (0x11, as the central); 20.33 s: the C6 is back as the peripheral (0x35, 8 FHS sent, none heard); encryption on again with a new EN_RAND; 20.62 s: it asks once more, encryption stops, the C3 refuses with 0x21, encryption on again; not asked again | 17252 sent, 0 dropped; 17244 packets, 0 lost, 0 underruns |

At the time of these runs the C6 port had `BTC_ROLE_SWITCH=1` by default; it is off by default since (Policy above),
so the same runs now need `-DSOFTBR_ROLE_SWITCH=1` on the C6 as well.

In all three runs the tone check found no break in 59535 blocks of 5 ms (the 230 to 310 blocks the computer lost
are on USB, after the board), and nothing crashed or rebooted. The old link carried on through the 6 quiet slots and
the 32 slots of FHS without a lost packet: the C3 sent its packets again until the C6 was back. The C6 as the new
central sends its FHS in every other slot pair (8 in the 32 slots, where the simulator has 16). The new peripheral
listens in every slot, so that leaves 8 chances; why the C6 takes every other pair was not looked into.

Both chips as the peripheral (2026-12-25), `-DSOFTBR_ROLE_SWITCH=1 -DSOFTBR_ROLE_SWITCH_ASK=2` on both, the sink asks
right after the link is up. R4 and R5 pause encryption and also make a new key every 40 s (a test build); R6 and R7 are
the version before, which stops and starts it.

| Run | Source, central before | Sink, central after | Switch | Audio after it |
|---|---|---|---|---|
| R4 | C3 | C6 | done (0x00) 0.20 s after it was asked for; encryption paused and resumed, once more for a new key | bitpool 10, 1114 packets sent and 721 dropped in 75 s, 19 underruns |
| R5 | C6 | C3 | the same, and two new keys | bitpool 10 for 35 s, then slowly up to 17; 0 dropped, 0 lost, 0 underruns |
| R6 | C3 | C6 | done (0x00), encryption stopped and started | bitpool 10, 671 sent and 547 dropped in 50 s |
| R7 | C6 | C3 | the same | bitpool 10 for 35 s, then slowly up to 15; 0 dropped |

So the switch itself worked between the two chips, but the link carried much less after it than before one (C3 to C6
bitpool 28, C6 to C3 17 to 20). Four things together did that, all changed on the same day:

- As the central the C6 took 1-slot packets only (R4, R6). It takes 3-slot packets now (`docs/hardware-hacks.md` 111).
- The new peripheral went on listening for its old central's packets: the slot it had come to expect them in, and how far
  ahead it made its key streams. Nothing it sent was acknowledged for the first 1.3 s. A switch starts afresh now (113).
- The link stands still for 0.25 to 0.3 s around a switch, and the rate control took what piled up for a slow link. The host
  tells it now (`btc_rate_stood_still`), and it starts to measure again (`docs/optimisations.md` 65).
- Two rules of the rate control went down for the same backlog, one after the other; the second of them held the bitpool
  there for 20 s.

The same pairs after that, 50 s each, encryption paused for the switch:

| Run | Source, central before | Sink, central after | Link stood still | Audio after it |
|---|---|---|---|---|
| R8 to R11 | C3 | C6 | 276 to 300 ms | bitpool 28 throughout, 1,972 to 1,974 packets each, 0 dropped, 0 lost, 0 underruns |
| R12, R13 | C6 | C3 | 249 and 242 ms | bitpool 28, then 23, and 23, then 20; 1,809 and 1,717 packets, 0 dropped, 0 lost, 0 underruns |

R12 and R13 went down although the link had room: as the new peripheral, the source took the time a packet waits for the
central for load. It counts its empty answers now (`docs/optimisations.md` 67), and the same pair, 110 s each, gave:

| Run | Source, central before | Sink, central after | Audio after it |
|---|---|---|---|
| R14, R15 | C6 | C3 | bitpool 28, 75 to 77 % load; 2,715 and 2,631 packets, 0 dropped, 0 lost, 0 underruns. R15 began at 13 and was at 28 within 20 s |
| R16, R17 | C6, the version before | C3 | bitpool 28, 23, then 17 from 20 s on, and 28, 23, then 17 from 80 s on; 0 lost |

So a switch costs the music nothing but the 0.25 to 0.3 s in which the link stands still.

### A new key on hardware

`BTC_LMP_KEY_TICKS` cut from 20 h to 40 s (2026-12-25), music for 90 s, then a call of a minute with a tone each way, then
music; both directions between the C3 and the C6, asked for by the central and by the peripheral.

| | From the request until it is on again | Encryption off | Heard |
|---|---|---|---|
| Music, pause and resume | 41 to 55 ms | 11 to 38 ms | no break, 0 packets lost |
| Music, stop and start (a peer without the feature) | 59 to 83 ms | 34 to 68 ms | no break, 0 packets lost |
| Call, pause and resume | 112 to 580 ms | 37 to 113 ms | at most 5 blocks of 20 ms broken or silent |
| Call, a peer without the feature | not asked for | | the link ends at the key's last age (22.5 h) and is set up again |
