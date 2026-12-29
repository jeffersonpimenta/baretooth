# Voice: HFP and HSP

Bluetooth Classic voice in BareTooth covers the Hands-Free Profile 1.8 (Audio Gateway and Hands-Free unit) and the
Headset Profile 1.2 (Audio Gateway and Headset), over RFCOMM, with SCO and eSCO links on the Soft-BR engine and the
CVSD and mSBC codecs.

## Layers

| Layer | File | Notes |
|---|---|---|
| Codecs | `src/voice_codec.[ch]` | CVSD at 64 kbit/s (8 kHz PCM), the mSBC H2 framing and reassembly. Bit order: `CVSD_BIT_ORDER_LSB_FIRST` |
| Audio | `src/voice_audio.[ch]` | PCM to 30-byte packets and back: CVSD, or mSBC (integer SBC encoder, 15 blocks, OI decoder); concealment |
| AT state machines | `src/hfp.[ch]` | HFP AG and HF, HSP AG and HS; one command in flight, ERROR for anything unknown |
| RFCOMM | `src/rfcomm.[ch]` | TS 07.10 basic option with RFCOMM 1.2 credits; initiator and responder; two DLCs |
| Voice link | `src/voice_link.[ch]` | SDP question, RFCOMM, the profile on the DLC; L2CAP, SDP and audio are the caller's |
| L2CAP, SDP | `third_party/softbr/p4_bt_classic/src/btc_l2cap_avdtp.*` | Local change: voice records, PSM 0x0003, an SDP client for one UUID |

The host and controller run in one program here: LMP runs in the host (`btc_lmp.cpp`) and talks to the engine via
vendor commands. Instead of HCI synchronous connection commands, LMP negotiates the synchronous link and a vendor
command (`BR_VS_SCO_ADD`) gives the engine the reserved slots.

## Records and channels

Our SDP records, AG side or HF side (both at once would not fit one SDP answer of 224 bytes):

| Record | Classes | RFCOMM channel | Profile | Features (SDP) |
|---|---|---|---|---|
| HFP Audio Gateway | 0x111F, 0x1203 | 1 | 0x111E 1.8 | 0x0021 (three-way calling, wide band speech), and 0x0002, 0x0004, 0x0008, 0x0010 and 0x00C0 with echo cancelling, voice recognition, a ring tone, voice tags and what the recognition does; Network 1 |
| HSP Audio Gateway | 0x1112, 0x1203 | 2 | 0x1108 1.2 | none |
| HFP Hands-Free | 0x111E, 0x1203 | 3 | 0x111E 1.8 | 0x00FE (three-way calling, CLI, voice recognition with its status and texts, volume, wide band), and 0x0001 with echo cancelling |
| HSP Headset | 0x1108, 0x1131, 0x1203 | 4 | 0x1108 1.2 | Remote volume control true |

Wide band speech (0x0020) is in both only with `cfg.wide_band` and a build that has mSBC.

AT+BRSF features for the AG are 0x7E1 (three-way calling, reject, enhanced call status and control, extended errors,
codec negotiation, HF indicators), plus optional bits when the application enables them: 0x02 (echo cancelling),
0x04 (voice recognition), 0x3000 (its status and texts), 0x08 (in-band ring tone) and 0x10 (voice tags). For the HF
they are 0xDFE (three-way calling, CLI, voice recognition with its status and texts, remote volume, enhanced call
status and control, codec negotiation, HF indicators), plus 0x01 for echo cancelling. S4 and T2 settings are omitted
because they need EDR eSCO packets, which these radios cannot send. Without `SOFTBR_VOICE_CALL_OPTIONS`, the AG
reports 0x360, the HF 0xB4, and the SDP records 0x0020 and 0x0034.

## Two calls, tones and the rest of HFP's options

`SOFTBR_VOICE_CALL_OPTIONS` (on by default) adds the parts of HFP a device may leave out:

| Part | As the gateway | As the hands-free unit |
|---|---|---|
| A second call | `softbr_voice_ring` or `softbr_voice_dial` during a call; `+CCWA`, `callheld`, `AT+CHLD=0` to `4` and, for one of two joined calls, `1<index>` and `2<index>`; `AT+CLCC` with both calls | `SOFTBR_VOICE_EVT_OTHER_CALL`; `softbr_voice_calls`; `softbr_voice_answer` takes a waiting call and holds the first |
| A call on hold instead of answered | `softbr_voice_hold_ringing`, `AT+BTRH`; `SOFTBR_VOICE_EVT_CALL` 5 | the same function and event; `softbr_voice_answer` takes it, `softbr_voice_hangup` ends it |
| Tones | `SOFTBR_VOICE_EVT_TONE` | `softbr_voice_tones` |
| Voice recognition | `cfg.assistant`, `softbr_voice_assistant`, `SOFTBR_VOICE_EVT_ASSISTANT` | the same function and event |
| What it does, and its texts | `cfg.assistant_status`, `softbr_voice_assistant_state`, `softbr_voice_assistant_text`; value 2 of `SOFTBR_VOICE_EVT_ASSISTANT`: the headset is ready | `SOFTBR_VOICE_EVT_ASSISTANT_STATE`, `SOFTBR_VOICE_EVT_ASSISTANT_TEXT` |
| Ring tone from the gateway | `cfg.in_band_ring`: the audio connection starts with the ringing, the microphone callback plays the tone | value 1 of `SOFTBR_VOICE_EVT_RING`: play none of our own |
| Battery and indicators | `SOFTBR_VOICE_EVT_BATTERY`; `softbr_voice_set_indicator` | `softbr_voice_set_battery`; `SOFTBR_VOICE_EVT_INDICATOR` |
| Safety mode (a helmet, a car) | `SOFTBR_VOICE_EVT_SAFETY` | `softbr_voice_set_safety` |
| The network's name | `cfg.network` | `SOFTBR_VOICE_EVT_NETWORK` |
| A number for a voice tag | `cfg.voice_tags`, `SOFTBR_VOICE_EVT_VOICE_TAG`, `softbr_voice_tag_number` within 10 s | `softbr_voice_ask_tag_number`, `SOFTBR_VOICE_EVT_VOICE_TAG` |
| Echo cancelling | `cfg.echo_cancelling`: our callbacks do it; `SOFTBR_VOICE_EVT_ECHO` 0 when the headset asks us to leave it off | `cfg.echo_cancelling`: the phone is asked to leave its own off (`AT+NREC=0`) |

The library has one current call and one other next to it (waiting, held or joined). What the gateway's indicators say
is worked out from the two. Their order is chosen so that no change passes through a state without a call: `call`, then
the start of a set-up, then `callheld`, then the end of a set-up.

A hands-free unit works the other way round, from indicators that arrive one at a time and in another order from each
make of phone. Three of its rules are worth knowing:
- After a second dialled call is over, the indicators look the same for a moment whether it was answered or failed. The
  unit waits up to a second before it says that there is no active call.
- The indicators do not say which of two calls is left when one ends. If this unit asked for it, it knows whose number
  stays; otherwise it says no number rather than the wrong one.
- For details that no indicator shows, it queries the phone's list of calls (`AT+CLCC`) after every change. This gives
  the numbers of dialled calls and of calls already active when it connected, and shows when two calls are joined.
  While they are joined it asks again every 5 s, since nothing tells it when one of them ends. A phone needs "enhanced
  call status" for this.
- For the indicators a call that was put on hold instead of answered is an active one. `+BTRH: 0` makes the difference,
  and since it is said only once, the unit asks (`AT+BTRH?`) when it connects while a call is on.

## Audio follows the call

The gateway tracks separately whether audio is wanted and whether it is up, because setting it up and releasing it both
take time (codec negotiation, then LMP). If a call ends while its audio is still being set up, the gateway releases the
audio as soon as it comes up, or cancels setup if the codec is not yet agreed. If a new call begins while the previous
one's audio is still releasing, it gets its own audio once that finishes. Audio that the other side releases is not set
up again by itself. A ringing call has audio only when the ring tone comes over it; the audio of a held call stays.

A hands-free unit has one command in flight at a time and room for six more; a caller's command is refused when those
slots are full. Internal updates (volume, battery, and the queries above) wait separately and go once with their latest
value. Codec offer replies and hang-ups go next ahead of anything waiting.

The connection counts as up for the gateway when the unit has asked its last question of the set-up: `AT+CMER`, then
`AT+CHLD=?` with three-way calling, and `AT+BIND?` with HF indicators. A unit that leaves the last ones out gets 2 s.

Tones and other commands go one at a time, each after the answer to the one before. Next to audio with an ESP32-C3 or S3
as the central that takes about 0.65 s for each, because it gives the ACL only some of the instances.

## Music on the same connection

Calling `softbr_voice_init` after `softbr_a2dp_sink_init` or `softbr_a2dp_init` adds calls to the running host before a
link exists. The host then serves the records for both, accepts AVDTP, AVCTP and RFCOMM alongside each other, and names
both in its class of device and inquiry response. Called on its own, it runs a voice-only host as before. The voice role
must match the audio role (a source is the gateway, a sink the hands-free unit, as phones and headphones are); anything
else is refused with `ESP_ERR_INVALID_ARG`.

- **The set-up goes one after the other**, because the two share the channel for service questions and because other stacks
  open the music first as well. On an outgoing link, music begins first; calls follow once the stream is configured, or
  after 4 s without one. On an incoming link, calls wait 2 s for the peer to begin. With a device that has calls only,
  `softbr_a2dp_connect_addr` returns once the service level connection is up and 6 s have passed since the link was
  set up.
- **A call goes before the music.** The radio has the slots for one of them: an eSCO link at T 6 leaves the ACL one packet
  in 3.75 ms, less than a stream needs. When either side asks for call audio, a source sends SUSPEND for its stream. It
  sends START again once the audio has been gone for a second, so that back-to-back calls or a codec retry do not
  briefly restart music. `softbr_a2dp_start` and `_stop` during a call set what happens after it.
  What counts is where the stream is going, not where it is (`btc_l2cap_avdtp.cpp:stream_will_run`): a START or SUSPEND
  that waits is withdrawn when the opposite is asked for, and one on its way is followed by the opposite. So a call in the
  moment the music starts suspends it too, a stop just before a call is not undone after it, and a stop followed at once by
  a start leaves the stream running. A headset that starts the stream in the middle of a call has it suspended until the
  call is over; if a phone does the same, a sink leaves it alone.
- **A sink** that the source does not suspend throws the music away while the audio of a call is up. With I2S it lends its
  channel to the call: the voice task sets the rate to 8 or 16 kHz and writes, the sink's task takes the channel back
  when the audio goes. One lock goes around both uses (`softbr_a2dp_sink.c:i2s_mtx`).
- **Voice recognition right after a call**: the audio that goes down then is still the call's. Both sides remember that
  (`hfp.c`, `old_audio` at the unit, a wanted audio at the gateway) and do not take its end for the end of the
  recognition, whose own audio follows.
- **The hop map** is judged by the stream's task while there is a stream, a call's packets counting as well, else by the
  event task.

## Connection

`voice_link_connect` starts from this side. It first queries the peer's HFP SDP record (AG side: 0x111E; HF side:
0x111F), falling back to its HSP record (0x1108, 0x1112) on the same SDP channel if none is found. It then opens the
RFCOMM L2CAP channel, the multiplexer, PN with credits (7), SABM, MSC, and the profile on the DLC. A peer that
connects to one of our channels gets the profile of that channel.

Both sides connecting at once:
- L2CAP: the two requests for PSM 0x0003 cross. The hands-free side's channel is kept: the AG side takes the
  peer's request and closes its own; the HF side answers the AG's with "no resources".
- RFCOMM multiplexer: both send SABM on DLCI 0. The side that opened the L2CAP channel is the session's initiator.
- DLC: the HF side refuses the AG's DLC while its own is opening; the AG side takes the HF's and gives its own up.
- A refused attempt of ours is tried again twice (HF side after 2 ticks, AG side after 5).
This is symmetric for two of ours. Against another stack the rules hold for our side only; a stack that refuses
ours while its own is refused could still fail both, and then the retry runs.

## Tests

`components/softbr_a2dp/test/voice/run.sh` (cc, -Wall -Wextra -Werror, ASan, UBSan):
- `test_voice_codec.c`: CVSD SNR per tone and level, idle pattern, bit order both ways, mSBC framing and loss.
- `test_cvsd_ref.c`: the 32-bit CVSD against its first, 64-bit form (tones, noise, full-scale squares, a sweep).
- `test_rfcomm_hfp.c`: FCS against known frames (SABM 1C, UA D7, DISC FD, UIH 70/AA), two RFCOMM ends with 6000
  bytes each way at MTU 672 and 48, damaged frames, refusal, T1, a session started by both, a scripted peer (no PN,
  no MSC, NSC, RPN, RLS, Test, FCoff/FCon, DM, DISC, credits from 0); HFP AG and HF (SLC, codec negotiation both
  ways, RING, CLIP, ATA, CHUP, ATD, VGS, VGM, ERROR for unknown commands), HSP AG and HS (CKPD=200), the AG against
  garbage and a 600-byte line, the HF against a silent AG and an old one (no BRSF, its own indicator order).
  With the call options: two calls through every change, each side's events in order and the numbers; tones, voice
  recognition by either side, the in-band ring, battery, `AT+BIA`, `+CME ERROR` numbers; a unit against other orders of
  the indicators and lists of calls of every shape, a gateway against a unit that never sends `AT+CHLD=?`. Audio that is
  still being set up or released when the call ends or the next one begins; a full queue; the set-up's order whatever
  else is asked for. Voice recognition's status and texts: with the audio and again, one side without the feature, odd
  and over-long lines, characters cut in two; the safety mode. 220 faults planted one at a time in this code each make
  it fail.
- `test_voice_host.cpp`: two Classic hosts of ours (btc_upper) with voice records over an in-memory L2CAP link: the
  records as a client sees them (whole, and in parts at a 48-byte MTU), an SDP answer of another stack (128-bit
  UUIDs), either side connecting, HSP fallback both ways, both sides at once, closed by the starter, the link lost.
  Music on the same link: set up by either side, a call between music and music, calls that end alone and come back, both
  sides at once, a headset for calls only, a speaker without calls, and a service question of the calls after every frame
  of the music's set-up.

## Engine: SCO and eSCO

`br_ll/br_sco.c` (with hooks in `br_engine.c`, `br_slave.c`, `br_air.c`, `br_fast.c`), both roles:
- SCO with HV3 (Tsco 6, 30 bytes, no FEC, no CRC, no retransmission) on the ACL's LT_ADDR; eSCO with EV3 (1 to 30
  bytes with a CRC, Tesco 6 to 18, a window of 0 or 2 slots) on its own LT_ADDR. Type 7 is HV3 or EV3 by the link.
  Nothing else: no HV1 or HV2, no EV4 or EV5, and no EDR packets (2-EV3 and up), which these radios cannot send.
- Vendor commands (`br_proto.h`): `BR_VS_SCO_ADD` 0x14 `[handle 2][esco][lt_addr][T][D][W][flags][len][idle]`
  (T, D, W in slots; flags bit 1: initialization 2), `BR_VS_SCO_REMOVE` 0x15 `[handle 2]` (what is queued runs out
  first), `BR_VS_GET_SCO_DIAG` 0x16 (`br_sco_diag_t`, also `br_engine_get_sco_diag`).
- Data: H4 type 0x03 on `BR_SCO_HANDLE` 0x0B01 both ways, 30 bytes. One packet to the host per instance, with the
  packet status flag in bits 4..5 of the handle's high byte: 0 good, 1 an EV3 whose CRC failed, 2 nothing received.
  The host sends one packet for each it gets (and two at the start); an empty queue sends the idle byte, a full one
  drops the oldest.
- Scheduling: the central queues an instance's voice items, then one ACL pair in the first free central slot after
  them (after the window), then the next instance. The peripheral works out that listening slot from the reservation
  alone (not from what it queued), so it hears a third-party central that sends ACL in the first free slot.
  ACL packets are capped to what fits before the next reserved slot (3 slots where 8 ticks are left), the window's
  slots are never used for ACL. Details: `docs/hardware-hacks.md` 84 and 85, `docs/optimisations.md` 49 and 50.
- eSCO window: the central sends its packet again in every window it queues (NAK: the report of the reserved pair
  comes too late), the peripheral sends again unless acknowledged; the first good packet of an instance counts. A
  central with 4 pairs (C6) queues it always.
- The C3/S3 central (`rx_holds_next_slot`): its radio cannot start anything in the slot after a reception, so it
  queues no window and refuses a link with one or with T other than 6 (LMP offers W 0 and holds the peer to 1-slot
  packets while the link is up). Instead, it gives the ACL a whole instance now and then: one in 4 at most while the
  ACL has traffic, or one in 128 for its polls otherwise. Such an instance is a lost packet both ways (an mSBC
  frame). `docs/hardware-hacks.md` 88.
- The peripheral keeps one pair of its pool for answers still on the air, so it needs 3 pairs or more (the C6 has 4;
  the C3 has fewer, and sends no voice as the peripheral).
- The second free central slot: the peripheral arms its exchange in the first free central slot of every instance.
  When nothing arrives there, it arms again in the second (slot 4 at Tsco 6), worked out from the reservation alone;
  on the C6 the report of an empty window comes early enough for that (below, "ACL in the second free slot"). After it
  answered a packet in the first, its report comes about 200 us before the second, short of its lead (about 700 us),
  so a central that sends in both free slots of one instance has its second packet answered an instance later.
  `BR_SCO_FLAG_ACL_SECOND` (flags bit 7 of `BR_VS_SCO_ADD`, a test, default off) makes our central send its ACL in
  the second free slot only, as a central of another make may; a C3/S3 central then gives up the instance after the
  one it yields too (the ACL's reception in slot 5 holds slot 0 of the next). Taken only where there is a second free
  slot (no window, or a C3/S3 central; `test_acl_second` in the counters says whether it is on): at Tsco 6 with a
  window the slot after it is the only free one. Where the ACL went is counted
  (`br_sco_diag_t` `acl_first`, `acl_second`, `acl_heard_first`, `acl_heard_second`).
- The hop map during a call: each slot hops on the map in force at its own clock (`br_i_afh_at`), including the
  reserved slots (Core Spec Vol 2 Part B 2.6.1: the same channel mechanism holds for them). Both sides therefore
  change maps at the instant of LMP_set_AFH even where items are not queued in time order (such as the peripheral's
  exchange next to voice, or an ACL pair ahead of a queued instance). A map whose instant has already passed takes
  effect at once (Part C 4.1.4), and the central refuses a new map before the last one's instant (`BR_VS_SET_AFH`
  0x0C, Part C 4.1). The central's voice pairs count in the channel statistics (`BR_VS_GET_CHAN_WINDOW`) as its ACL
  pairs do, so the adaptive map has something to judge while the ACL is quiet. `docs/hardware-hacks.md` 91.

Tests (`host/Makefile`, `make test`): `sim_duplex --voice sco | esco | esco-w [--pool N]` runs both roles on both
nodes over an encrypted link through these phases: voice alone, voice with L2CAP frames both ways, voice alone again,
an encryption pause (silent packets and no frames while off), voice removal, and 3-slot frames afterwards. One extra
run uses a link that was never encrypted. The simulator holds the engine to its radio pool in these runs (an RX with
its answer counts two; the peripheral gets 8 items, the C6's). Checks: one packet per instance (3 %), a good share
that depends on the loss, nothing twice, the frames all arrive, and with the window at 8 items retransmissions both
ways and packets recovered in the window.

| Run (1 % loss, 30 ppm unless said) | Voice good, lowest node | ACL next to voice, each way at once |
|---|---|---|
| SCO, 4-item central, 8 seeds | 94.4 to 95.8 % (HV3 hands the simulator's bit errors on) | 99 to 103 kbit/s |
| eSCO no window, 4 seeds | 94.4 to 95.7 % | 100 to 103 kbit/s |
| eSCO window, 4-item central, 8 seeds | 94.8 to 96.2 % (99.75 % while the ACL is idle) | 98 to 104 kbit/s |
| eSCO window, 8-item central, 8 seeds | 99.4 to 99.8 % | 99 to 104 kbit/s |
| the same, C6 receiver model, 8 seeds | 99.4 to 99.8 % | 99 to 104 kbit/s |
| eSCO window, 8 items, 5 % loss, 40 ppm | 98.0 % | 91 to 92 kbit/s |
| eSCO no window, 5 % loss, 40 ppm | 87.6 % | 86 to 90 kbit/s |
| SCO, C3 receiver model, 3 % loss, 40 ppm | 89.6 % | 96 kbit/s |

`sim_duplex --voice MODE --afh-change`: after the usual phases, runs 6 s of lossless voice with no map changes, then
6 s with six hop map changes (every channel, 20 to 58 left out, and the 40 even channels, in turn), each from an
instant 200 ms ahead. Neither node loses any packet beyond the first phase (aside from instances a C3 central yields,
where the peripheral misses only those in which the central's own packet did not go out), and no transmission falls
off the active map from 10 ms after each instant on. A second map before the last one's instant is refused. In
`make test` for SCO, eSCO with a window (8 items), the C3 central and the C6 receiver, both roles on both nodes:
0 packets lost in both phases, 2 530 to 5 690 transmissions checked, none off the map.

`sim_duplex --voice esco --acl-second`: the central sends its ACL in the second free central slot only (checked: no
pair in the first, 90 % of them heard by the peripheral; with a window the test is declined and the first slot used:
`--voice esco-w --acl-second`, 865 pairs, 854 heard). With the C6
receiver model the peripheral armed an exchange in both free slots of every instance and heard 847 of the central's
851 pairs in the second (1 % loss); L2CAP frames both ways at 103 kbit/s (101 to 103 with the first slot), voice 96.0
to 97.0 % good. The C3 central gives up two instances for each pair: 16.6 to 17.3 kbit/s against 20.4, 33.5 % of the
instances yielded against 20 %, voice 64 % good both ways against 77 % (its own reception) and 97 % (the peripheral's,
entry 93 of `docs/hardware-hacks.md`); the peripheral heard 114 to 116 of its 118 pairs.

## Audio: codecs and concealment

`src/voice_audio.[ch]`: `voice_audio_tx_need` / `voice_audio_tx` make the 30-byte packet of the next instance from
PCM (CVSD: 30 samples at 8 kHz; mSBC: a 120-sample frame at 16 kHz for the first packet of the frame, nothing for
the second). `voice_audio_rx` takes a packet with its status (0 good, 1 an EV3 whose CRC failed, 2 nothing) and
outputs PCM (CVSD 30 samples; mSBC 0, 120 or 240).
- mSBC: the library's integer SBC encoder (`sbc_enc.c`, `SBC_ENC_FIXED`) at 16 kHz mono, 8 subbands, loudness,
  bitpool 26 and 15 blocks (set after `sbc_enc_init`, which offers 4 to 16 in steps of 4), with the mSBC header
  (0xAD, two reserved bytes, the CRC over them and the scale factors); `msbc_wrap` adds H2 and the pad byte. The
  receiver reassembles with `msbc_rx_push` and decodes with the OI decoder in mSBC mode (`sbc_dec.c`).
- mSBC keeps time by the packets (60 samples each), not by the frames' sequence numbers: a frame is concealed when the
  output is a frame and a half behind before a frame that came (so in the lost frame's place), or two frames behind
  when none comes. The reassembler's own placeholders are not used: they misplace frames when packets are lost before
  the stream starts or when both halves of a frame are lost.
- Concealment (`voice_plc_*`): the pitch period of the last 30 ms played (normalised correlation, 2.5 to 15 ms) is
  repeated; full level for 10 ms, then a fade over 40 ms; back to received audio through a 2 ms cross-fade. The
  history goes on with the repetition, so that it stays continuous in time for the next loss.
- The decoders are kept in step through a loss, which is where most of the error after a loss came from:
  - CVSD: the repetition is encoded from the decoder's own loop state and the bits decoded, so that the step size
    and the decimator follow the signal as the sender's do. The bits of a packet were made from input 36 samples
    ahead of what it plays (the interpolator and the decimator), so the encoder is fed the repetition that far ahead.
  - mSBC: a frame of silence is decoded instead of the lost one (its filters in a known state), and the first 36
    samples of the next good frame (the synthesis filter settling) come from the repetition before a 16-sample
    cross-fade: the structure of the example concealment in the HFP specification.
- `silence` in `voice_audio_t`: lost audio silent instead (to compare; the decoders are handled the same).

Host test (`test_voice_audio.c`, in `test/voice/run.sh`; a 4 s tone at -12 dBFS, random losses, SNR of a fitted
sine):

| Tone | No loss | 1 % packets lost: concealed / silent | 5 % lost: concealed / silent |
|---|---|---|---|
| CVSD 440 Hz | 38.3 dB | 37.1 / 21.0 dB | 35.1 / 13.0 dB |
| CVSD 1 kHz | 34.6 dB | 34.5 / 21.0 dB | 34.4 / 12.9 dB |
| CVSD 1.5 kHz | 25.8 dB (near slope overload) | 25.7 / 19.8 dB | 25.5 / 12.7 dB |
| mSBC 440 Hz | 70.8 dB | 43.9 / 18.1 dB | 34.9 / 10.0 dB |
| mSBC 1 kHz | 75.5 dB | 47.1 / 18.1 dB | 35.6 / 10.0 dB |
| mSBC 1.5 kHz | 67.4 dB | 48.8 / 18.0 dB | 36.5 / 10.0 dB |

CVSD's filters (289 taps at 64 kHz) are the costly part. They run in 32 bits: the interpolator's sums are exact in
32 bits (the encoder's bits are those of the 64-bit form), the decimator keeps y / 8 and folds its symmetric taps
(145 multiplies an output instead of 289); `test_cvsd_ref.c` holds them to the 64-bit form (equal bits, PCM within
4, RMS under 0.9). `docs/optimisations.md` 52.

Also: the repetition of a 300 Hz tone matches the tone that went on to 88 dB over its first 10 ms and is silent
after 50 ms; mSBC with 0 to 3 packets lost before the stream and both halves of two frames lost stays within 1.5
frames of 60 samples a packet; 400 packets of random bytes give no more output than their time.

End to end in the simulator (`sim_duplex --voice MODE --audio cvsd|msbc`, built with `SIM_VOICE_AUDIO=1` in
`host/Makefile`): each node sends a tone through `voice_audio_tx`, the H4 SCO path, the engine and the air (with
the simulator's loss, bit errors and drift) to the peer's engine and `voice_audio_rx`. The received tone is fitted
and its SNR and level checked both ways, with each node as central once. Node 0 sends 1 kHz; node 1 sends 440 Hz
(CVSD) or 5 kHz (mSBC, which narrow band speech would not carry). About 7 s of audio each way per role:

| Run | SNR, four directions | Concealed |
|---|---|---|
| SCO HV3, CVSD, 1 % loss, 30 ppm | 31.8 to 35.3 dB (the simulator's bit errors are played) | 0.8 to 2.3 % |
| eSCO EV3 no window, CVSD, 5 % loss, 40 ppm | 32.6 to 34.3 dB | 6.9 to 13.1 % |
| eSCO EV3 window, 8 items, mSBC, 1 % loss | 55.4 to 73.3 dB | 0 to 0.4 % |
| eSCO EV3 no window, mSBC, C6 model, 5 % loss | 27.0 to 35.1 dB | 12.7 to 22.1 % of frames |
| SCO HV3, CVSD, C3 central, 3 % loss, 40 ppm | 31.4 to 35.2 dB | to the central 7.9 to 8.5 % (with the instances given to the ACL), to the peripheral 0.9 to 1.2 % |
| eSCO EV3 no window, mSBC, C3 central, 5 % loss | 19.9 to 30.0 dB | to the central 32 to 33 % of frames, to the peripheral 13.6 to 13.9 % |

mSBC loses a whole frame (two packets) for one lost packet, so its concealed share is about twice the packet loss;
with the window it is near zero. The C3 central runs give the ACL (L2CAP frames both ways in these runs) about one
instance in 5. Since 0.2.0 the central's packet still goes out in such an instance (`docs/hardware-hacks.md` 93), so
only the central's own reception loses it (before: 7.1 to 8.3 % concealed both ways with CVSD, 24.2 to 30.7 % of mSBC
frames). Checks: 28 dB (CVSD) or 45 dB (mSBC) where under 1 % is concealed, 20 dB where more, 18 dB past 30 %; the
level within 15 %.

## LMP

`btc_lmp_set_voice(lmp, true)` puts SCO, HV3, EV3, CVSD and transparent data in the feature page (nothing of HV2,
u-law, A-law, EV4, EV5 or EDR eSCO). `btc_lmp_sync_open2(lmp, types, air_mode)` asks for a link: `BTC_SYNC_EV3`
(eSCO: EV3, Tesco 6, Wesco 2 or 0, 30 bytes) and/or `BTC_SYNC_HV3` (SCO: HV3, CVSD only). With both set, it tries
eSCO first when the peer's features include EV3, falling back to SCO if that fails, and reports only the final
outcome to the host (HFP's D1 after the S settings). `btc_lmp_sync_open(lmp, esco, air_mode)` asks for one type,
and `btc_lmp_sync_close` removes the link. The ops:
`sync_request` (the peer asks; false refuses with 0x0D), `sync_add` (agreed: give the engine the slots,
`BR_VS_SCO_ADD`; false refuses with 0x0D), `sync_remove`, `on_sync` (the outcome of a request of either side),
`on_sync_removed`.
- What we take: 64 kbit/s each way, the rate of CVSD and mSBC. An EV3 carries 30 bytes at most, so eSCO is EV3 both
  ways with 30 bytes at Tesco 6 (Tesco 8 with 30 bytes would be 48 kbit/s), a window of 0 or 2 slots, D even and
  below T; SCO is HV3 at Tsco 6. As the central on a radio that holds the slot after a reception (the C3 and S3:
  `btc_lmp_set_voice_radio`, default `BTC_RX_HOLDS_NEXT_SLOT` from `port/rwbt`) no window. LMP agrees only on what
  `BR_VS_SCO_ADD` takes.
- PDUs: LMP_SCO_link_req (43), LMP_remove_SCO_link_req (44), LMP_eSCO_link_req and LMP_remove_eSCO_link_req
  (escape 4, 12 and 13), LMP_accepted(_ext) and LMP_not_accepted(_ext). The transaction's TID is the initiator's, in
  every PDU of it; an LMP_accepted(_ext) with another TID is not taken for ours.
- eSCO negotiation (Core Spec Vol 2 Part C 4.6.2): if we can accept a proposal, we configure the engine first and
  accept it. Otherwise we reply with our own set using negotiation state 4 (the received set had unsupported values),
  keeping the peer's values where we support them (its window when we take one, its D as the peripheral, its air
  mode). Each transaction allows up to three counter-proposals from us (each side's transaction has its own three),
  after which we send LMP_not_accepted_ext with the reason for the unsupported field (0x20 packet type, length or
  window; 0x1C interval; 0x1B offset). The air mode is the host's and is not negotiated: 0x1D at once; transparent
  data on SCO (no CRC for mSBC) is refused with 0x1D too.
- As the central: handle 1, eSCO LT_ADDR 2 (the ACL's is 1), Dsco/Desco 2, initialization 1. We answer a peripheral's
  request with our own request: negotiation state 0 when we only fill in handle, LT_ADDR and D, state 1 when we
  change a value it could have had, and state 4 when it asks for one we do not support. Its D and timing control
  flags are not checked since the central fills them in, and its counter-proposal must keep our handle, LT_ADDR and
  timing control (it may not negotiate them).
- As the peripheral: a central's request we can take is accepted (the engine first, then LMP_accepted); a SCO request
  we cannot take is refused (SCO has no counter proposals: 0x20 for HV1 or HV2, 0x1C, 0x1B, 0x1D). Our own request
  carries no handle and no LT_ADDR.
- Collision: the central's transaction goes on, the peripheral's is refused with 0x23; the peripheral's host hears the
  outcome of the central's. While a role switch is under way a request is refused with 0x2A and none is made; no
  switch is taken (0x2A while voice is asked for, 0x21 while it is up) or asked for meanwhile. Our host's request
  refused as a collision (0x23 before the central's own request, 0x2A) is asked again after about a second, twice at
  most, and not followed by SCO (which would go into the same collision); a request of the peer meanwhile ends it.
  An acceptance is matched by type as well as TID (LMP_accepted for SCO, LMP_accepted_ext for eSCO).
- One link at a time: a second is refused with 0x0A, new parameters for the link that is up with 0x20.
- The controller refusing a link LMP agreed on (`BR_VS_SCO_ADD` answered with an error after `sync_add`, which on the
  boards does not wait): `btc_lmp_sync_add_failed` removes it at LMP level at once (LMP_remove_(e)SCO_link_req, reason
  0x0D) and tells the host (`on_sync_removed` 0x0D). A `sync_add` that says no before LMP agrees is not followed by an
  SCO request either. With LMP's checks this needs a change of the link's state in
  between (a role switch, the link going); it has not been seen.

Tests: `test_lmp_voice_links` and `test_lmp_voice_negotiation` (`p4_bt_classic/test/host`, built twice, with and
without `BTC_RX_HOLDS_NEXT_SLOT`) cover a peripheral that insists on a 2-slot window against a central that holds the
slot after a reception (three counter-proposals with W 0 and state 4, 0x20, then SCO for CVSD; mSBC receives 0x20),
the same against a central that takes a window, and the same initiated by the peripheral. They also cover a central
or peripheral offering 2-EV3 at Tesco 12 then EV5 (countered with EV3, Tesco 6), and a peer refusing eSCO (falling
back to SCO for CVSD from either role, reporting 0x1A for eSCO alone, or going straight to SCO with nothing for mSBC
when the peer lacks eSCO in its features). Further cases test crossing requests from either role and between two of
our hosts with SCO allowed (yielding one eSCO link, no SCO tried), controller refusal after LMP agreement, and a role
switch under way. `test_lmp_voice_review`: a phone that asks 2-EV3 first on five calls in a row (countered each
time), a peripheral's D 0 and an odd one (state 0), SCO with transparent data from either side (0x1D), a stray
LMP_accepted_ext during an SCO request, 0x2A and 0x23 (asked again, no SCO), and the controller refusing a
counter-proposal we took (no SCO after it).

`sim_duplex --voice esco --lmp-peer CASE` (`make test`, with and without the C3 central at 3 % loss): node 0 runs our
LMP through the engines and the air, while node 1 runs a scripted peer that insists on a window (`insist-w2`), offers
2-EV3 then EV5 at Tesco 12 (`offer-t12`), refuses eSCO (`refuse-esco`) or asks at the same moment as we do (`race`).
Our node runs as central and as peripheral (with the C3 central: central only), followed by the voice phases on the
agreed link and LMP removal. Outcomes: insist-w2 eSCO W 2 (C3 central: SCO after three counters), offer-t12 eSCO
Tesco 6 W 2 (C3 central: W 0), refuse-esco SCO, race the central's request; with `--audio msbc` mSBC refused goes to
CVSD (the tones checked), in both roles (the second run used to start with CVSD left over from the first).

The end of a call with a C3 central (`sim_duplex --voice esco --c3 --voice-end`, 2026-12-24): the peripheral lets go of
the voice slots when it accepts `LMP_remove_eSCO_link_req`, and its answer waits for a poll from the central. The
central still kept the slots for silent voice, giving ACL one instance in 128 for polls. As a result, the answer took
up to 0.46 s from a C6, 3.6 s from a C3, and 3.4 s once on the boards, during which the application saw every packet
lost and could not begin the next call. A central that has not heard voice for 32 instances (120 ms) now gives every
second one to the ACL until it hears voice again: 0.13 s from a C6, 0.15 s on average and 0.31 s at most from a C3,
the same with SCO and with 5 to 10 % loss. On the boards (2026-12-24, a C3 gateway and a C6, ten calls and a ring tone
each time) the gateway's audio ended at most 0.18 s after the other side's, 3.4 s before.

## On the boards

- Host glue (`btc_host.cpp`, `btc_host_voice.h`, Local change): the voice role of the host: the voice records and
  PSM 0x0003 for RFCOMM, H4 SCO packets both ways (`btc_host_voice_sco_send` and a receive callback), the LMP ops to
  `BR_VS_SCO_ADD` and `BR_VS_SCO_REMOVE`, and the controller's counters (`BR_VS_GET_SCO_DIAG`) fetched every second.
  `BR_VS_SCO_ADD`'s answer carries its sub-opcode: a refusal goes from the receive thread to the event task, which
  calls `btc_lmp_sync_add_failed`. The hop map during a call: the event task asks for the channel window every 10 s
  (the A2DP source's stream task does this for a stream; a voice host has none) and judges it with `btc_afh.h` when the
  audio link was up all through it.
- Tests (`btc_host_voice_set_test`, `softbr_voice_set_test`, all off by default): the ACL in the second free slot as
  the central (`BR_SCO_FLAG_ACL_SECOND` from the next audio link on), L2CAP echo requests of 1 to 120 bytes kept in
  flight (a load for the ACL; `btc_upper_echo` counts the answers), and a new hop map every few seconds as the central
  while audio is up (every channel, 20 to 58 left out, the 40 even ones, in turn; the adaptive map waits meanwhile).
- API (`include/softbr_voice.h`, `src/softbr_voice.c`): init (AG or HF side, HSP only, wide band, SCO for CVSD),
  scan, connect, ring, answer, hang up, audio on and off, gains, the microphone and speaker callbacks, outputs
  (callback, USB blocks for `tools/sink_capture.py`, I2S), and a status with the air and CPU counters. The audio task
  (priority 12) decodes each packet, sends one back for each, drops what it is too late for and sleeps a tick after
  10 ms of work without a break, so that an overloaded chip plays with gaps but keeps the link
  (`docs/optimisations.md` 53). The audio connection: mSBC on eSCO only, CVSD on eSCO with SCO after it (LMP's
  fallback; SCO only with `sco`). As the AG, an mSBC connection that fails (refused, or a peer without eSCO in its
  features) runs codec negotiation again without mSBC (`hfp_ag_codec_failed`: +BCS: 1, CVSD, for the rest of the
  service level connection). The status has where the ACL went next to voice, the tests' counters and LMP's fallbacks.
- Radio ports: EV3 receptions (`docs/hardware-hacks.md` 87); the C3/S3 central gives the ACL whole instances (88);
  the C6 peripheral retries an instance when its radio has no slot free yet (89).
- Example: `examples/voice_bench` (a tone each way, fitted in 20 ms blocks; see [voice-bench.md](voice-bench.md)).

## Hardware

2026-12-19, an ESP32-C6 and an ESP32-C3 side by side; the C3 is always the central (as the peripheral it sends no voice), and
each is the Audio Gateway once per codec. 5 minutes a run, tones both ways at -12 dBFS (the AG sends 1 kHz, the HF
440 Hz with CVSD and 5 kHz with mSBC), fitted in 20 ms blocks. SNR: the mean over the 5 s windows after the first
(the first holds the start).

| Run | Good packets, C6 / C3 | SNR to the C6 / to the C3 | Worst 20 ms block | Codec CPU, idle: C6 / C3 |
|---|---|---|---|---|
| mSBC, eSCO EV3 T 6 W 0, C6 AG | 99.20 / 99.21 % | 50.7 / 47.3 dB | 36.9 / 33.4 dB | 17.9, 33.9 / 17.2, 38.0 % (70 s run) |
| mSBC, eSCO EV3, C3 AG | 99.21 / 99.21 % | 47.3 / 50.7 dB | 33.4 / 36.9 dB | |
| CVSD, SCO HV3, C6 AG | 99.20 / 99.21 % | 37.2 / 34.2 dB | 28.2 / 33.6 dB | -, 18.6 / -, 14.8 % (32-bit form) |
| CVSD, SCO HV3, C3 AG | 99.20 / 99.21 % | 34.2 / 37.2 dB | 33.6 / 28.1 dB | 50.1, 20.1 / 40.2, 17.3 % (32-bit form) |
| CVSD, eSCO EV3 T 6 W 0, C6 AG | 99.21 / 99.21 % | 37.2 / 34.2 dB | 28.2 / 33.6 dB | 29.0, 27.8 / 22.8, 31.6 % |
| CVSD, eSCO EV3, C3 AG | 99.21 / 99.21 % | 34.2 / 37.2 dB | 33.6 / 28.1 dB | 26.9, 29.1 / 23.1, 30.3 % |

- Every lost packet is an instance the C3 central gave to the ACL (0.79 %, one in 128 for the polls of an idle ACL;
  `docs/hardware-hacks.md` 88): nothing else was lost on the air, and the C6 peripheral missed one instance in about
  80 000 at most. No 20 ms block under 20 dB in any 5 s window after the first; 6 to 15 packets are dropped by the
  audio task while the link starts.
- The tones are what the host tests give: CVSD 34.5 dB at 1 kHz and 38.3 dB at 440 Hz without loss; mSBC 47 to 51 dB
  with the yields' frames concealed (the host test: 47.1 dB at 1 kHz with 1 % lost).
- CPU (the codecs and the concealment, from `codec_us`; a packet each way is due every 3.75 ms): CVSD in its first,
  64-bit form took the whole C6 as an SCO Audio Gateway (the task watchdog 5 s into the audio, then the link lost on a
  supervision timeout). The 32-bit form ran, at about 1.4 to 1.5 ms for a packet each way; with the loop's state and
  the eight sums in registers, 0.73 ms (C6) and 0.80 ms (C3) at least (`docs/optimisations.md` 52). The C6's share
  varies with radio interrupts (22 to 30 %).
- Overload test (`VOICE_BENCH_BURN_US=3000`: the C6 Audio Gateway's speaker callback spins 3 ms of every 3.75 ms):
  the link and the call stayed up for 90 s, the idle task kept 2 %, a fifth of the packets were dropped.
- Two boards of ours: no headset, phone or computer has been tried on the other side yet.

2026-12-22 (voice2), the same boards and tones, the C3 always the central. Each call's link was negotiated by the new
LMP (eSCO EV3 T 6 W 0 every time: two of ours agree at once). While audio was up, the C3 changed the hop map every
20 s (`VOICE_BENCH_HOP_FLIP=20`: every channel, 20 to 58 left out, and the 40 even ones, in turn; 15 changes a call,
each from an instant 200 ms ahead, followed by the C6 peripheral). 5 minutes a run; v2-m1 and v2-m2 ran before entry
93 of `docs/hardware-hacks.md` (the C3's own packet in the instances it gives to the ACL), the others with it.

| Run | Good packets, C6 / C3 | SNR to the C6 / to the C3 | Worst 20 ms block | Codec CPU, idle: C6 / C3 |
|---|---|---|---|---|
| v2-m1 mSBC, C6 AG, before 93 | 99.19 / 99.20 % | 50.7 / 47.2 dB | 36.9 / 33.4 dB | 30.8, 25.4 / 17.2, 36.7 % |
| v2-m2 mSBC, C3 AG, before 93 | 99.20 / 99.20 % | 47.2 / 50.6 dB | 33.4 / 32.8 dB | 32.3, 21.7 / 16.2, 36.2 % |
| v2-f1 mSBC, C6 AG | 99.99 / 99.20 % | 73.5 / 47.2 dB | 36.9 / 33.4 dB | 29.9, 27.9 / 17.0, 36.9 % |
| v2-f2 mSBC, C3 AG | 99.99 / 99.21 % | 74.5 / 50.7 dB | 74.5 / 36.9 dB | 25.0, 31.0 / 16.9, 37.0 % |
| v2-f3 CVSD, eSCO, C6 AG | 99.99 / 99.21 % | 37.5 / 34.2 dB | 36.8 / 33.6 dB | 32.4, 23.6 / 23.5, 29.0 % |
| v2-f4 CVSD, eSCO, C3 AG | 99.99 / 99.21 % | 34.2 / 37.2 dB | 34.2 / 27.9 dB | 29.8, 27.6 / 23.4, 29.0 % |
| v2-g3 CVSD, eSCO, C6 AG, CVSD in RAM | 99.99 / 99.20 % | 37.5 / 34.2 dB | 33.3 / 33.6 dB | 28.1, 28.5 / 19.3, 36.2 % |
| v2-g4 CVSD, eSCO, C3 AG, CVSD in RAM | 99.97 / 99.19 % | 34.2 / 37.2 dB | 33.3 / 28.1 dB | 29.8, 24.7 / 19.3, 35.0 % |
| i5 mSBC, C6 AG, the review fixes merged | 99.99 / 99.20 % | 73.7 / 47.2 dB | 73.7 / 33.4 dB | 23.2, 32.1 / 17.2, 37.4 % |
| i6 CVSD, eSCO, C6 AG, the review fixes merged | 99.99 / 99.21 % | 37.5 / 34.2 dB | 36.8 / 33.6 dB | 22.5, 32.2 / 19.2, 39.3 % |

- The map changes cost nothing seen: before entry 93 every lost packet was still an instance the C3 gave to the ACL
  (v2-m1: 665 lost at the C6 for 663 given), as on 2026-12-19 without map changes; 0 or 1 instance missed a call.
- With entry 93 the C6 gets the C3's packet in those instances too: 3 to 22 lost in 82 000 at the C6, its mSBC tone at
  73.5 to 74.5 dB (no frame concealed), CVSD at its codec's 34.2 and 37.5 dB. The C3's own reception still loses
  them (0.79 %).
- No crash, assert or reboot; LMP's SCO fallback and the controller's refusal path were not needed (counted: 0).
- CPU: in the voice2 build of v2-f3, the C6's CVSD took at least 1 168 us per packet pair, up from 738 to 757 on
  2026-12-19 with the same code 2 KB further on in flash (90 s A/B runs of both builds: 756 and 1 174 us). With the
  loops and taps in RAM (`docs/optimisations.md` 56) it dropped to 668 to 675 us on the C6 and 682 us on the C3
  (v2-g3, v2-g4). mSBC on the C6 took 25 to 33 % in these calls against 18 % in 2026-12-19's 70 s run; its encoder
  and decoder still run from flash.

ACL in the second free slot (`VOICE_BENCH_ECHO=60`, L2CAP echo requests of 60 bytes, two in flight, from the C3
central; mSBC, C6 AG; 2 minutes each):

| Run | Echo answers | C3's ACL pairs, heard by the C6 | C6's exchanges in the second slot | Instances given to the ACL | Good packets C6 / C3 | SNR to the C6 / to the C3 |
|---|---|---|---|---|---|---|
| v2-e1 first free slot | 9.0 to 9.8 a second (540 to 588 bytes) | 5 438, 96.7 % | 65 % of instances | 16.7 % | 99.96 / 83.3 % | 71.4 / 31.6 dB |
| v2-e2 second free slot (`VOICE_BENCH_ACL_SECOND`) | 8.4 to 8.6 a second (504 to 516 bytes) | 4 848, 98.8 % | 94 % | 30.0 % (two for each pair) | 70.0 / 70.0 % | 19.4 / 28.6 dB |

- The C6 peripheral hears a central that sends its ACL in the second free slot only: it armed an exchange there in 94
  % of the instances and heard 98.8 % of the C3's pairs. The echo load got through at 90 % of the first slot's rate
  (the C3's pairs are fewer because it gives the ACL one instance in 4 at most, and each pair there takes two).
- Voice in v2-e2 is the test's cost on a C3 central (two instances lost both ways for each pair) and not a
  peripheral's: its SCO queue also ran under and over (3 314 and 3 299 packets in 2 minutes, not looked into further:
  the test mode only), which the C6's tone figure includes.

A2DP next to it (`rowa`, 180 s, the C3 a source and central, the C6 a USB sink, voice2's images): v2-a2 sent 10 361
packets, 0 dropped, 0 underruns, 0 breaks (86 losses on the USB side). v2-a1, right after the voice sessions, had one
link restart on the C6 5 s into the stream (its supervision timeout; the source went on without noticing) and one
broken 5 ms block there; the integration branch's first board check had the same. Found since: the bench reset the C3
under the link. Each serial port opened on an ESP32-C3 resets it, and the scripts open it twice after flashing (the 2 s
check of `flash.sh`, then the logger). An instance that had paged the C6 in between was gone a second later, the C6
kept the dead link for its 5 s supervision timeout, and the logged instance got in right after. With the C3 booted once
(`rowf.sh`: flashed without a reset, started by the port its logger opens) row A ran one link
(`docs/peripheral-role.md`, "A sink's own page and a source that pages it").

## Two calls on the boards

2026-12-24, `examples/voice_bench` with `VOICE_BENCH_MANUAL=1`, commands typed on both consoles by a script that waits
for what the other board reports; the C3 pages in every run. Each step below was seen on the board it names, in three
runs: the C3 as the gateway, the C6 as the gateway, and the C3 as the gateway with a ring tone of its own.

- Battery 40 % at the gateway, signal and battery levels at the hands-free unit, within 30 ms.
- A call with its number, answered; eight tones, all in order (3.8 s with the C3 as the gateway next to mSBC audio).
- A second call waits (its number at the unit) and is refused; a third is taken, the first held; swapped, joined, both
  ended with one command. Each change took 0.1 to 0.35 s, and each side named the same numbers throughout.
- Voice recognition started by the unit with audio in 0.1 s, ended by the gateway.
- What the assistant does and its texts, in two runs, one with each board as the gateway: "listens", "thinks", "speaks",
  a text replaced and one appended, one of 200 bytes and one with characters of two and three bytes arrive within 0.2 s
  (0.3 s for the long one) next to mSBC audio; "listen to me" while it speaks; ended by either side and with the audio.
  The unit's safety mode on, off and on.
- A number dialled by the unit, a second one next to it, that one ended and the first back, then the last number again.
- The ring tone: audio was up within 0.14 s of the call, and went on through the answer.

mSBC audio stayed up through all of it (tones measured at 25 to 33 dB, the blocks around a change included).

The same day, with the call list, the calls that are named by their index, and audio that follows the call (45 steps with
the C3 as the gateway, the same 45 with the C6, 10 with a ring tone of its own; each count below is of the gateway's events):
- Joined calls shown as joined at the unit; one of them alone with the other held, either way round; one ended, the other
  going on; two connected with each other, which ended both here.
- Hanging up with another call waiting: the first ends, the second rings, and its audio comes up once when it is taken.
- A call answered and ended within 40 ms has no audio afterwards. One that ends with the next answered at once: its audio
  down once, the next one's up once. One codec offer for every request.
- The gateway's network name at the unit, and `AT+NREC=0` at the gateway.

## Calls on hold on the boards

2026-12-25, `examples/voice_bench` with `VOICE_BENCH_MANUAL=1` and music, 54 steps each seen on the board it names, once
with the C6 as the gateway and once with the C3; the C3 pages in both. All of them in both runs.

- A call that rings goes on hold from the headset or the gateway, and both say so (response and hold). There is no call
  audio until it is taken; then it comes up as for an answered call.
- Taken or ended by either side, with a held call that is ended or refused never having had audio; the next call rings
  as usual, and the music goes on after the last one.
- The headset asks for the number of a voice tag, without a call and during one, and has it in 0.05 to 0.6 s.

## Music and calls on the boards

2026-12-25, `examples/voice_bench` with `VOICE_BENCH_MUSIC=1`: the gateway is an A2DP source as well and plays a tone, the
headset a sink that looks for breaks in it. 40 steps, each seen on the board it names, once with the C6 as the gateway and
once with the C3; the C3 pages in both. All 40 in both runs.

- Music plays; a call comes in, is answered, the stream is suspended and the audio comes up; hung up, the audio goes and
  the music is back 0.8 to 1.4 s later without a command. The same with a call that the headset dials.
- Music stopped and started during a call: nothing until the call is over, then what was asked for last.
- The link ended during the music and during a call: both are back within 4 s of its return, the music by itself.
- Two calls in a row: the music waits for the end of the second.

No packet of music was lost and no buffer of the source ran empty. The bitpool stays about where it was over a call, 23 to
28 from the C6 to the C3 and 25 to 28 from the C3 to the C6 (`docs/optimisations.md` 63). The mSBC tones of the calls came
at 50 to 74 dB in most stretches of 5 s. With the C6 as the gateway about 2 % of its voice packets did not reach the C3, as
without music; they are concealed, but one block of 20 ms in 250 was heard to be broken in the middle of a call. 1 to 3
blocks are broken or silent where a call begins.

The service level connection is up 2 s after the link, as the music goes first. Free heap after the start of both:
26 KB for a C3 as the gateway and source, 34 KB as the headset and sink, 160 and 170 KB for a C6.

## State and what is next

Done:
- Host: RFCOMM, the AT state machines, SDP records and client, the voice link, all host-tested.
- Engine: SCO and eSCO in both roles, LMP for SCO and eSCO requests of either side, in
  `make test` and the host tests.
- Audio (`voice_audio.c`): CVSD and mSBC through 30-byte packets with concealment, host-tested and end to
  end in `sim_duplex --audio`, in `make test`.
- On the boards: the host glue, `softbr_voice.h`, `examples/voice_bench`, the C3 central's yields, the C6
  peripheral's retry, CVSD in 32 bits; C6 and C3, both as either side, CVSD (SCO and eSCO) and mSBC, 5 minutes each,
  tones both ways (above).
- Devices that are not ours: LMP negotiates within what the engine takes and falls back from eSCO to SCO (CVSD) and
  from mSBC to CVSD. A link the controller refuses is removed at LMP level and reported to the host. Both sides change
  the hop map during a call at the instant, and the voice host updates it. The peripheral's listening in the second
  free central slot was measured with a test central that sends its ACL only there, and the C3/S3 central's own packet
  still goes out in an instance it gives to the ACL. Simulator only: the negotiation against the scripted peers
  (insist-w2, offer-t12, refuse-esco, race), the controller's refusal path, and the adaptive map's judging of a call's
  channels (the forced maps ran on hardware). Hardware: the calls and tests below.
- A review of that: LMP's counter-proposals are counted per transaction, a peripheral's D is not checked, transparent
  data on SCO is refused, acceptances are matched by type, collisions are retried instead of falling back to SCO, and
  no SCO follows a controller refusal. `BR_SCO_FLAG_ACL_SECOND` applies only where a second free slot exists, and
  simulator checks verify what they claim (`test_lmp_voice_review`, `sim_duplex --acl-second`, `--afh-change`,
  `--lmp-peer`).

Open:
- A second call, tones and voice recognition with a phone or a headset of another make: the orders of the indicators
  are from the specification and from what other stacks are known to do, tried against scripts only.
- A headset, a phone and a computer on the other side (needs a person at the bench): the LMP and AT dialects of
  other stacks (the negotiation has met only the scripted peers of `sim_duplex --lmp-peer`), whether a phone accepts
  EV3 with W 0 from a C3/S3 central (else SCO), a phone central's hop maps and ACL slots.
- The init flag: as the central we will always ask for initialization 1 (the host does not see the clock); a call
  that is up when CLK[27:1] wraps gets one irregular interval, the same on both sides.
- The peripheral hears the second free central slot when nothing came in the first, but not after it answered a
  packet there (its report comes about 200 us before the second, its lead is about 700 us): a central that sends ACL
  in both free slots of one instance has the second answered an instance later. Two exchanges armed at once with the
  second's answer picked in the radio interrupt would close it (`docs/hardware-hacks.md` 92).
- The C3/S3 central: an instance given to the ACL still loses the peer's packet (an mSBC frame for the C3's speaker):
  0.8 % while idle, up to one in 4 while the ACL is busy (AT commands, LMP); T other than 6 is not agreed to. A
  quality gap next to a C6, one way since 0.2.0.
- An EV3 needs a length byte of 42 or more where the radio takes its length from the sync word; the C3/S3 central
  relies on its own LAP's (`docs/hardware-hacks.md` 87).
- The central sends a new hop map once the last one's instant has passed, without also waiting for the baseband
  acknowledgement of the last LMP_set_AFH (maps come 10 s apart at the least). A new set of parameters for a link
  that is up is refused (0x20), not negotiated.
- CPU: CVSD takes about 0.68 ms of every 3.75 ms on the C6 and C3 now that its loops run from RAM (about twice that
  on a lost packet, because concealment runs the encoder). mSBC takes 17 to 33 % from flash, and its share moved with
  the build on the C6, so it may want the same as CVSD. A shorter interpolator (two stages) would be the next step if
  a chip runs short. The idle task keeps 22 to 38 % in every run above.
- The C3 prints `BLE_ERR_x_84_x_144` once or twice a session; not from `port/rwbt`, not traced (no effect seen).
