# The sink: the board as a speaker

`softbr_a2dp_sink_init` starts the library as a sink (`softbr_a2dp_sink.h`, with the full API in its comments; the
example is [`examples/a2dp_sink`](../../../examples/a2dp_sink)). The audio goes from the media packets through the SBC
decoder (`src/sbc_dec.c`), a jitter buffer and a drift correction (`src/sink_jbuf.c`), and the volume to:

- a PCM callback, always when one is set: 256 stereo frames at a time;
- an I2S DAC or amplifier (`SOFTBR_A2DP_SINK_OUT_I2S`): BCLK, WS and DOUT pins, an optional MCLK, and an optional
  enable pin with either polarity, switched on before I2S starts and off before it stops;
- the board's USB serial port (`SOFTBR_A2DP_SINK_OUT_USB`), for `tools/sink_capture.py`, which writes a WAV file.

## Buffer and clock

The output has the clock: the I2S DAC's, or the callback's if it blocks (`pcm_cb_paces`), or the system timer's. The
source's clock differs from it by up to a few hundred ppm, so a buffer without a correction would run dry or fill up
within minutes to hours. The buffer is held at its target (`buffer_ms`, 150 ms) by taking out or adding one sample at a
time, spread over 64 samples by linear interpolation, at most `max_correction_ppm` (1000). In the host test a source
300 ppm fast or slow, with packets late by up to 80 ms, streams for an hour without an underrun, with the average
within 9 ms of the target.

The delay reported to the source (AVDTP delay reporting, for lip sync) is the buffer's target, the I2S buffers and
`output_delay_ms` for what the application buffers after the callback.

## Memory

RAM beyond what both roles share, at the defaults: 47 KB for the jitter buffer, 4.2 KB for the decoder, the packet
parser and the state, 4 KB for the output task's stack, 3.8 KB for the I2S buffers (8 KB for the USB port's). A source
has a 32 KB PCM ring, a 16 KB media queue and a 12 KB encoder task stack instead.

## Leaving it out

An application that is only a source can leave the sink out with `CONFIG_SOFTBR_A2DP_SINK=n`. That saves about 5 KB of
flash: the sink's side of the protocol layer. The linker drops the runtime, the decoder and the I2S driver (together
about 36 KB) by itself when nothing calls them.

## What it exchanges with the source

A sink:

- takes the volume the source sets (AVRCP absolute volume), has a cap for small speakers, reads the track, the play
  position, repeat and shuffle and the source's battery, and sends keys (play, pause, next, fast forward) to the
  source's player;
- goes through the source's folders and tracks, and gets the picture of the track and those of the lists, when
  `SOFTBR_BROWSING` and `SOFTBR_COVER_ART` are on.

## Music and calls

Music and calls can share the one link. Call `softbr_voice_init` (`softbr_voice.h`) after `softbr_a2dp_sink_init` to
make
the board a headset or a car kit, or after `softbr_a2dp_init`, with
`SOFTBR_VOICE_AG`, to have it take the place of the phone. Start the music's
side first, and both before `set_scan` and before connecting.

```c
softbr_a2dp_sink_config_t music = SOFTBR_A2DP_SINK_CONFIG_DEFAULT();
music.device_name = "my headset";
music.outputs = SOFTBR_A2DP_SINK_OUT_I2S;
music.i2s.bclk = 4; music.i2s.ws = 5; music.i2s.dout = 6;
ESP_ERROR_CHECK(softbr_a2dp_sink_init(&music));

softbr_voice_config_t calls = SOFTBR_VOICE_CONFIG_DEFAULT();
calls.side = SOFTBR_VOICE_HF;
calls.outputs = SOFTBR_VOICE_OUT_I2S;            /* the sink's DAC: no pins of its own */
softbr_voice_set_mic_cb(fill_from_microphone, NULL);
ESP_ERROR_CHECK(softbr_voice_init(&calls));

softbr_a2dp_sink_set_scan(true, true);           /* a phone finds a headset for music and calls */
```

- A call interrupts the music. A source's stream is suspended when the call's audio is asked for and starts again by
  itself
  a second after it ended. Meanwhile `softbr_a2dp_write` with a timeout waits it out and takes nothing, so a file goes
  on
  where it stopped.
- A sink with an I2S output lends it to the call: `outputs = SOFTBR_VOICE_OUT_I2S` in the voice configuration, without
  pins
  of its own. The speaker callback gets the call's sound as always.
- Connecting returns when the music is there; the calls follow within a few seconds (`SOFTBR_VOICE_EVT_CONNECTED`).
- An ESP32-C3 or S3 sends no voice on a link that the other side opened: there the board has to connect
  ([Limits](integration.md#6-limits-and-coexistence)).

[`docs/voice.md`](../../../docs/voice.md#music-on-the-same-connection) has the details.
