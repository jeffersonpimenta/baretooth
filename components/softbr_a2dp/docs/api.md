# softbr_a2dp API Reference

Public headers: `components/softbr_a2dp/include/softbr_a2dp.h` (the source, and what source and sink share), `softbr_a2dp_sink.h` (the sink, [below](#sink-softbr_a2dp_sinkh)), and `softbr_voice.h` (HFP/HSP voice, documented in its header and [`docs/voice.md`](../../../docs/voice.md)).

All public functions are declared with C linkage (`extern "C"`). All functions are thread-safe unless noted otherwise. Only one Classic link is supported at a time.

## Macros

### `SOFTBR_A2DP_CONFIG_DEFAULT()`

Initializer macro for `softbr_a2dp_config_t`:

```c
#define SOFTBR_A2DP_CONFIG_DEFAULT() { \
    .device_name = "BareTooth",        \
    .legacy_pin = "0000",              \
    .sbc_bitpool = 35,                 \
    .prefer_44k1 = true,               \
    .store_bonds = true,               \
}
```

## Types

### `softbr_a2dp_config_t`

Configuration passed to `softbr_a2dp_init`.

| Field | Type | Description |
|---|---|---|
| `device_name` | `const char *` | Local Classic device name (UTF-8, up to 63 characters). If `NULL`, defaults to `"BareTooth"`. |
| `legacy_pin` | `const char *` | PIN for pre-2.1 peers without Secure Simple Pairing (up to 15 characters). If `NULL`, defaults to `"0000"`. |
| `sbc_bitpool` | `uint8_t` | Starting SBC bitpool in `10..53`; the stream adapts it to the link from there. `0` or any value outside `10..53` defaults to `35` (about 229 kbit/s at 44.1 kHz joint stereo). |
| `prefer_44k1` | `bool` | If `true`, select 44.1 kHz when the sink offers both 44.1 kHz and 48 kHz. |
| `store_bonds` | `bool` | If `true`, persist link keys in NVS namespace `"softbr_a2dp"` so `softbr_a2dp_connect_last` works across restarts. If `false`, keep bonds in RAM only. |

### `softbr_a2dp_device_t`

Inquiry result describing a discovered Bluetooth Classic device.

| Field | Type | Description |
|---|---|---|
| `addr` | `uint8_t[6]` | BD_ADDR in little-endian order (`addr[5]` is the MSB, `addr[0]` is the LSB). |
| `class_of_device` | `uint32_t` | 24-bit Class of Device from the inquiry FHS packet. |
| `clock_offset` | `uint16_t` | 15-bit clock offset from inquiry; speeds up subsequent paging. |
| `page_scan_rep` | `uint8_t` | Page scan repetition mode: `0` (R0), `1` (R1), or `2` (R2). |
| `rssi` | `int8_t` | Received signal strength in dBm. |
| `is_audio_sink` | `bool` | `true` when Class of Device major class is Audio/Video (`0x04`) or the Rendering bit (`0x040000`) is set. |
| `name` | `char[64]` | NUL-terminated UTF-8 remote name, or a generated fallback string built from Class of Device and address. |

### `softbr_a2dp_state_t`

Link and stream state reported in `softbr_a2dp_status_t.state` and `SOFTBR_A2DP_EVT_STATE`.

| Enumerator | Value | Description |
|---|---|---|
| `SOFTBR_A2DP_IDLE` | `0` | No active scan or connection (also returned before init). |
| `SOFTBR_A2DP_SCANNING` | `1` | Inquiry or name resolution in progress. |
| `SOFTBR_A2DP_CONNECTING` | `2` | Paging or establishing ACL with a bonded peer. |
| `SOFTBR_A2DP_PAIRING` | `3` | LMP authentication or pairing in progress. |
| `SOFTBR_A2DP_CONFIGURING` | `4` | SDP discovery and AVDTP stream configuration in progress. |
| `SOFTBR_A2DP_CONNECTED` | `5` | Audio channel open (AVDTP OPEN), not streaming. |
| `SOFTBR_A2DP_STREAMING` | `6` | Audio streaming active (AVDTP START). |

### `softbr_a2dp_status_t`

Snapshot populated by `softbr_a2dp_get_status`.

| Field | Type | Description |
|---|---|---|
| `state` | `softbr_a2dp_state_t` | Current link/stream state. |
| `bonded` | `bool` | `true` if at least one bonded device is stored. |
| `encrypted` | `bool` | `true` if the current ACL link is encrypted. |
| `secure` | `bool` | `true` if it is encrypted with AES-CCM (Secure Connections: `SOFTBR_SECURE_CONNECTIONS`, and the device has it too); otherwise the cipher is E0. |
| `avrcp` | `bool` | `true` if the AVRCP channel is open (volume and media keys). |
| `sample_rate` | `uint32_t` | Negotiated SBC sample rate (`44100`, `48000`, or `32000` after `softbr_a2dp_set_sample_rate(32000)`), or `0` before negotiation. |
| `bitpool` | `uint8_t` | Current SBC bitpool (adapts to link load while streaming). |
| `peer_addr` | `uint8_t[6]` | BD_ADDR of the current or last-connected/bonded peer (little-endian). |
| `peer_name` | `char[64]` | NUL-terminated name of the current or last-connected/bonded peer. |
| `packets_sent` | `uint32_t` | Media packets sent since the link came up. |
| `packets_dropped` | `uint32_t` | Media packets dropped due to RF backpressure. |
| `pcm_underruns` | `uint32_t` | Count of times the PCM ring ran dry while streaming. |
| `last_disconnect_reason` | `uint8_t` | HCI disconnect reason code of the last link loss. |

### `softbr_a2dp_event_t`

Event identifier passed to `softbr_a2dp_event_cb_t`.

| Enumerator | Value | `arg` meaning |
|---|---|---|
| `SOFTBR_A2DP_EVT_STATE` | `0` | New state cast from `softbr_a2dp_state_t`. |
| `SOFTBR_A2DP_EVT_MEDIA_KEY` | `1` | Remote-control key cast from `softbr_a2dp_key_t`. |
| `SOFTBR_A2DP_EVT_VOLUME` | `2` | Updated volume in `0..127`. |
| `SOFTBR_A2DP_EVT_PLAYER_MODE` | `3` | The device wants another mode: `mode << 8 \| value` (`softbr_a2dp_mode_t`). Nothing has changed until the application calls `softbr_a2dp_set_player_mode`. |
| `SOFTBR_A2DP_EVT_BATTERY` | `4` | The device reported its battery status, a `softbr_a2dp_battery_t`. |

### `softbr_a2dp_key_t`

AVRCP pass-through media key values delivered with `SOFTBR_A2DP_EVT_MEDIA_KEY`.

| Enumerator | Value |
|---|---|
| `SOFTBR_A2DP_KEY_PLAY` | `1` |
| `SOFTBR_A2DP_KEY_PAUSE` | `2` |
| `SOFTBR_A2DP_KEY_STOP` | `3` |
| `SOFTBR_A2DP_KEY_NEXT` | `4` |
| `SOFTBR_A2DP_KEY_PREV` | `5` |
| `SOFTBR_A2DP_KEY_VOL_UP` | `6` |
| `SOFTBR_A2DP_KEY_VOL_DOWN` | `7` |
| `SOFTBR_A2DP_KEY_FAST_FORWARD` | `8` |
| `SOFTBR_A2DP_KEY_REWIND` | `9` |
| `SOFTBR_A2DP_KEY_MUTE` | `10` |
| `SOFTBR_A2DP_KEY_RELEASED` | `0x80` |

Fast forward and rewind are held: they come once when pressed, and once more with `SOFTBR_A2DP_KEY_RELEASED` added when they are let go.

### `softbr_a2dp_event_cb_t`

```c
typedef void (*softbr_a2dp_event_cb_t)(softbr_a2dp_event_t event, uint32_t arg, void *ctx);
```

Callback invoked from the library's `softbr_a2dp` FreeRTOS task (never from an ISR) when state, media keys, or volume change. The task polls the host every 50 ms. Keep the callback short.

### `softbr_a2dp_bond_t`

Entry returned by `softbr_a2dp_bonds`.

| Field | Type | Description |
|---|---|---|
| `addr` | `uint8_t[6]` | Paired device BD_ADDR (little-endian). |
| `name` | `char[64]` | NUL-terminated stored device name. |
| `checked` | `bool` | The pairing showed who is at the other end (`softbr_a2dp_set_security`). |
| `secure` | `bool` | The pairing was one with Secure Connections. |

## Functions

### `softbr_a2dp_init`

```c
esp_err_t softbr_a2dp_init(const softbr_a2dp_config_t *cfg);
```

Initializes NVS when `store_bonds` is `true` or `CONFIG_ESP_PHY_CALIBRATION_AND_DATA_STORAGE` is enabled. It never erases NVS: if `nvs_flash_init()` returns `ESP_ERR_NVS_NO_FREE_PAGES` or `ESP_ERR_NVS_NEW_VERSION_FOUND`, it logs a warning and continues with bonds in RAM only. It then starts the chip's BLE controller and Soft-BR radio port, loads stored bonds if enabled, starts the Classic host tasks, verifies the Soft-BR ping, and creates the `softbr_a2dp` event task. Call once (or retry after a failure).

Parameters:
- `cfg`: Configuration struct, or `NULL` to use `SOFTBR_A2DP_CONFIG_DEFAULT()`.

Return values:
- `ESP_OK`: Library started.
- `ESP_ERR_INVALID_STATE`: Already initialized, or `softbr_a2dp_sink_init` or `softbr_voice_init` was called this boot.
- `ESP_ERR_NOT_SUPPORTED`: The chip's radio port failed to start, or Soft-BR did not answer the host's ping.
- `ESP_ERR_NO_MEM`: Memory, semaphore, queue, or task allocation failed.
- `ESP_ERR_TIMEOUT`: Radio init timed out on the C3/S3 port.
- Other `esp_err_t`: Failure from `nvs_flash_init()`, `esp_bt_controller_init()`, `esp_bt_controller_enable()`, or `esp_vhci_host_register_callback()`.

### `softbr_a2dp_backend`

```c
const char *softbr_a2dp_backend(void);
```

Returns a static string identifying the compiled radio port, such as `"esp32c6 libble_app hook"`, `"esp32c3 rwbt arbiter"`, or `"esp32s3 rwbt arbiter"`. Safe to call before `softbr_a2dp_init`.

### `softbr_a2dp_set_event_cb`

```c
void softbr_a2dp_set_event_cb(softbr_a2dp_event_cb_t cb, void *ctx);
```

Registers or replaces the event callback. Safe to call before or after `softbr_a2dp_init`.

Parameters:
- `cb`: Callback function, or `NULL` to disable notifications.
- `ctx`: User context pointer passed verbatim to `cb`.

### `softbr_a2dp_scan`

```c
int softbr_a2dp_scan(softbr_a2dp_device_t *out, int max_out, uint32_t duration_ms, bool resolve_names);
```

Disconnects any active link, runs a blocking GIAC Classic inquiry, and writes discovered devices to `out` sorted with audio sinks first and strongest RSSI first.

Parameters:
- `out`: Destination array for discovered devices.
- `max_out`: Capacity of `out`. Values above `16` are capped at `16`.
- `duration_ms`: Inquiry duration in milliseconds (typically `5000..10000`). Converted to 1.28 s inquiry units and clamped to `2..12` units (about 2.56 s to 15.36 s).
- `resolve_names`: If `true`, briefly pages up to the first 4 discovered audio sinks that do not already have a cached bonded name to request `LMP_name_req` (adds about 1 s per device).

Return values:
- `>= 0`: Number of devices written to `out` (`0..min(max_out, 16)`).
- `-1`: Library is not initialized, `out` is `NULL`, `max_out <= 0`, Soft-BR did not answer ping, or `HCI_Inquiry` failed.

### `softbr_a2dp_connect`

```c
esp_err_t softbr_a2dp_connect(const softbr_a2dp_device_t *dev);
```

Disconnects any existing link, pages `dev`, runs LMP setup, authentication/pairing (using a stored link key if present, otherwise SSP Just Works or legacy PIN), encryption, SDP, and AVDTP OPEN. Blocks until the audio channel is open or the attempt fails (up to about 30 s: 3 page attempts of 5.5 s for R0/R1 or 10.6 s for R2, plus up to 12 s for upper-layer setup).

Parameters:
- `dev`: Device descriptor, typically obtained from `softbr_a2dp_scan`.

Return values:
- `ESP_OK`: Audio channel open (`SOFTBR_A2DP_CONNECTED`).
- `ESP_ERR_INVALID_STATE`: Library is not initialized, or an incoming link connected while connectable (that link stays).
- `ESP_ERR_INVALID_ARG`: `dev` is `NULL`.
- `ESP_ERR_NOT_SUPPORTED`: Soft-BR did not answer ping.
- `ESP_ERR_TIMEOUT`: No answer to paging, or the audio channel did not open within 12 s.
- `ESP_ERR_NOT_ALLOWED`: Peer answered and refused the audio channel (for example, it is busy with another phone or computer).
- `ESP_FAIL`: `HCI_Create_Connection` failed, pairing/authentication failed, or the ACL link was lost during setup.

### `softbr_a2dp_connect_addr`

```c
esp_err_t softbr_a2dp_connect_addr(const uint8_t addr[6]);
```

Connects to a device by BD_ADDR alone. Uses `clock_offset = 0` and `page_scan_rep = 1` (R1), unless `addr` is already in the bond table, in which case its saved `clock_offset` and `page_scan_rep` are reused.

Parameters:
- `addr`: 6-byte little-endian BD_ADDR.

Return values:
- Same as `softbr_a2dp_connect` (`ESP_ERR_INVALID_ARG` if `addr` is `NULL`).

### `softbr_a2dp_connect_last`

```c
esp_err_t softbr_a2dp_connect_last(void);
```

Connects to the most recently used device in the bond list, using its stored link key, clock offset, and page scan repetition mode.

Return values:
- `ESP_ERR_INVALID_STATE`: Library is not initialized.
- `ESP_ERR_NOT_FOUND`: No bonded device is stored.
- Otherwise, same return values as `softbr_a2dp_connect`.

### `softbr_a2dp_connect_nearest`

```c
esp_err_t softbr_a2dp_connect_nearest(uint32_t scan_ms);
```

Scans for `scan_ms` (without name resolution, up to 12 results), picks the discovered audio sink with the highest RSSI, and connects to it.

Parameters:
- `scan_ms`: Inquiry duration in milliseconds (same clamping as `softbr_a2dp_scan`).

Return values:
- `ESP_ERR_INVALID_STATE`: Library is not initialized.
- `ESP_ERR_NO_MEM`: Temporary scan buffer allocation failed.
- `ESP_ERR_NOT_FOUND`: Scan found no audio sink (or scan returned an error).
- Otherwise, same return values as `softbr_a2dp_connect`.

### `softbr_a2dp_start`

```c
esp_err_t softbr_a2dp_start(void);
```

Sends AVDTP START and blocks up to 3 s until the stream enters `SOFTBR_A2DP_STREAMING`. Returns `ESP_OK` immediately if already streaming, also right after a `softbr_a2dp_stop` that had not gone out yet. During a call (`softbr_voice_init` next to the source) it returns `ESP_OK` at once, and the music starts when the call is over.

Return values:
- `ESP_OK`: Streaming active.
- `ESP_ERR_INVALID_STATE`: Library is not initialized, no AVDTP channel is open, or called from one of the library's event callbacks (it would wait for that callback to finish; call it from your own task).
- `ESP_FAIL`: ACL link dropped while waiting.
- `ESP_ERR_TIMEOUT`: Peer did not start streaming within 3 s.

### `softbr_a2dp_stop`

```c
esp_err_t softbr_a2dp_stop(void);
```

Clears the PCM ring buffer and resampler state immediately. If currently streaming, requests AVDTP SUSPEND while keeping the ACL and AVDTP channels open. During a call the music then does not come back after it.

Return values:
- `ESP_OK`: Request accepted (also returned if already stopped or idle while initialized).
- `ESP_ERR_INVALID_STATE`: Library is not initialized.

### `softbr_a2dp_disconnect`

```c
esp_err_t softbr_a2dp_disconnect(void);
```

Synchronously disconnects the active ACL link (if up), aborts controller activity, resets upper layers, and returns the state to `SOFTBR_A2DP_IDLE`.

Any operation in progress (a list, a picture, or a call) ends with an error in its callback, on the host's task as always. Do not hold a lock that such a callback takes, or disconnecting waits for up to 3 s and returns before the callback has run.

Return values:
- `ESP_OK`: Disconnected (or already idle).
- `ESP_ERR_INVALID_STATE`: Library is not initialized.

### `softbr_a2dp_write`

```c
size_t softbr_a2dp_write(const int16_t *pcm, size_t frames, uint32_t sample_rate, int channels, int timeout_ms);
```

Writes 16-bit signed PCM frames into the host's stereo ring buffer, resampling linearly when `sample_rate` differs from the negotiated A2DP rate (44100, 48000 or 32000 Hz). On the way down to a 32 kHz stream, 44.1 and 48 kHz input first passes the 31-tap low-pass described under `softbr_a2dp_lowpass`. The ring size is `BTC_PCM_RING_FRAMES` (default 8192 frames, about 185 ms at 44.1 kHz).

Parameters:
- `pcm`: Input PCM samples (1 sample per frame for mono; interleaved left, right for stereo).
- `frames`: Number of input frames.
- `sample_rate`: Input sample rate in Hz. Passing `0` uses the negotiated output rate (or `44100` before negotiation).
- `channels`: `1` (mono, duplicated to both channels) or `2` (interleaved stereo).
- `timeout_ms`: Pacing behavior.
  - `timeout_ms > 0`: Waits up to `timeout_ms` until the ring buffer drops to at most 2205 frames (about 50 ms at 44.1 kHz). While no stream runs (not started, stopped, a call) it stays at that level: the write returns 0 after `timeout_ms`, and the sound goes on where it stopped when the stream starts, with nothing left out. Use this to pace producers that can run ahead, such as file players.
  - `timeout_ms <= 0`: Never waits. Use this for producers driven by an external clock. Only the newest 2205 frames written while the stream was starting are kept, so the sound does not lag.

Return values:
- Number of input frames accepted (`0..frames`). Unaccepted frames are dropped and counted in the host's dropped-frame counter (reported by `softbr_a2dp_diag_text`).
- Returns `0` if the library is not initialized, `pcm` is `NULL`, `frames == 0`, or `channels` is neither `1` nor `2`.

### `softbr_a2dp_write_sbc`

```c
size_t softbr_a2dp_write_sbc(const uint8_t *sbc, size_t len, int timeout_ms);
```

Streams SBC frames as stored in a file (8 subbands). Each frame is re-encoded at the bitpool the link carries and at the current volume (`sbc_transcode_frame`), so a file stored at bitpool 53 plays on any link. Frames must be at the stream's sample rate; check with `softbr_a2dp_sbc_frame_info` and `softbr_a2dp_get_status`.

- Takes whole frames only and returns the bytes taken; write the rest again together with what follows.
- `timeout_ms`: waits for room as `softbr_a2dp_write` does.

### `softbr_a2dp_sbc_frame_info`

```c
size_t softbr_a2dp_sbc_frame_info(const uint8_t hdr[4], uint32_t *sample_rate, uint32_t *samples);
```

Reads the 4-byte SBC frame header at `hdr`. Returns the frame's length in bytes, and its sample rate and samples per channel through the non-`NULL` pointers; `0` if it is not a frame `softbr_a2dp_write_sbc` takes.

### SBC encoder: `softbr_a2dp_sbc_encoder_new`, `_free`, `_frame_bytes`, `softbr_a2dp_sbc_encode`

```c
#define SOFTBR_A2DP_SBC_FRAME_SAMPLES 128u
softbr_a2dp_sbc_encoder_t *softbr_a2dp_sbc_encoder_new(uint32_t sample_rate, uint8_t bitpool);
void softbr_a2dp_sbc_encoder_free(softbr_a2dp_sbc_encoder_t *enc);
size_t softbr_a2dp_sbc_encoder_frame_bytes(const softbr_a2dp_sbc_encoder_t *enc);
size_t softbr_a2dp_sbc_encode(softbr_a2dp_sbc_encoder_t *enc, const int16_t *pcm, int channels, uint8_t *out, size_t cap);
```

An encoder for making `.sbc` files on the device, separate from the stream (it works with the Bluetooth stack down). `sample_rate` is `44100` or `32000`; joint stereo, 16 blocks, 8 subbands, loudness allocation, at `bitpool` `2..250` (53, as `tools/to_sbc.sh` stores, gives files `softbr_a2dp_write_sbc` re-encodes at the link's bitpool). `softbr_a2dp_sbc_encoder_new` returns `NULL` for another rate, a bitpool out of range, or when out of memory.

`softbr_a2dp_sbc_encode` takes `SOFTBR_A2DP_SBC_FRAME_SAMPLES` sample frames of PCM at the encoder's rate (`channels` 1 or 2, interleaved) and writes one frame of `softbr_a2dp_sbc_encoder_frame_bytes(enc)` bytes at `out`; it returns `0` when `cap` is smaller than a frame.

### `softbr_a2dp_lowpass_reset`, `softbr_a2dp_lowpass`

```c
#define SOFTBR_A2DP_LOWPASS_TAPS 31u
void softbr_a2dp_lowpass_reset(softbr_a2dp_lowpass_t *lp);
void softbr_a2dp_lowpass(softbr_a2dp_lowpass_t *lp, int16_t *l, int16_t *r);
```

The low-pass `softbr_a2dp_write` applies to 44.1 or 48 kHz PCM on its way down to a 32 kHz stream, for making 32 kHz files the same way: flat to 13 kHz, -6 dB at 15 kHz, -40 dB from 17 kHz (at 44.1 kHz input; 48 kHz input sees the response about 9 % higher). One state per stereo stream; pass every input frame in order, in place, before resampling.

### `softbr_a2dp_set_sample_rate`

```c
void softbr_a2dp_set_sample_rate(uint32_t hz);
```

From the next connect on: `32000` asks for a 32 kHz stream when the device offers it (more SBC bitpool on the same air time; sound up to about 15 kHz after the low-pass); any other value restores the usual 44.1 kHz choice. `softbr_a2dp_get_status()` reports the rate the link got. Not yet run on hardware.

### `softbr_a2dp_set_volume`

```c
esp_err_t softbr_a2dp_set_volume(uint8_t volume);
```

Sets the playback volume. Updates the software PCM gain curve (40 dB range, muted at `0`) and sends AVRCP `SetAbsoluteVolume` when AVRCP is connected.

Parameters:
- `volume`: Volume level in `0..127`. Values above `127` are clamped to `127`.

Return values:
- `ESP_OK`: Volume updated.
- `ESP_ERR_INVALID_STATE`: Library is not initialized.

### `softbr_a2dp_get_volume`

```c
uint8_t softbr_a2dp_get_volume(void);
```

Returns the current volume in `0..127` (reflecting local changes and AVRCP updates from the peer). Default after `softbr_a2dp_init` is `100`. Returns `0` before initialization.

### `softbr_a2dp_get_status`

```c
void softbr_a2dp_get_status(softbr_a2dp_status_t *out);
```

Copies a snapshot of the current link and stream status into `*out`. Does nothing if `out` is `NULL`. Before initialization, zeroes `*out` (`state == SOFTBR_A2DP_IDLE`).

### `softbr_a2dp_set_scan`

```c
esp_err_t softbr_a2dp_set_scan(bool discoverable, bool connectable);
```

Enables or disables Classic inquiry scan (`discoverable`) and page scan (`connectable`) so another device can find and connect to this board as the peripheral of the link. Both are off after `softbr_a2dp_init`. A new device can pair only while `discoverable` is `true`; `(false, true)` allows known bonded devices to reconnect without allowing new pairings. See [`docs/peripheral-role.md`](../../../docs/peripheral-role.md) for per-chip peripheral support.

Return values:
- `ESP_OK`: Scan state updated.
- `ESP_ERR_INVALID_STATE`: Library is not initialized.
- `ESP_FAIL`: Controller rejected the HCI command.

### `softbr_a2dp_set_pairing`, `softbr_a2dp_answer_pairing`, `softbr_a2dp_pairing_key`

```c
esp_err_t softbr_a2dp_set_pairing(softbr_a2dp_pairing_mode_t mode, softbr_a2dp_pairing_cb_t cb, void *ctx);
esp_err_t softbr_a2dp_answer_pairing(uint32_t id, bool yes);
esp_err_t softbr_a2dp_pairing_key(uint32_t id, char key);
```

Asks a person before a new device pairs, for sources, sinks and calls alike. Needs `SOFTBR_PAIRING_CONFIRM`. Without a call to it, a device that is allowed to pair at all (`softbr_a2dp_set_scan`) does so by itself. May be called before the init functions. Devices already paired are not asked about again, and neither are headphones that we connect to: they were picked already.

| Mode | For | What the callback gets |
|---|---|---|
| `SOFTBR_A2DP_PAIRING_AUTO` | the default | nothing |
| `SOFTBR_A2DP_PAIRING_BUTTON` | a board with a button | `ASK`: may this device pair? |
| `SOFTBR_A2DP_PAIRING_DISPLAY` | a board with a button and a display | `COMPARE`: does the other device show `number` too? `SHOW`: `number` is to be typed on the other device. `ASK` when that one has no display |
| `SOFTBR_A2DP_PAIRING_KEYBOARD` | a board with keys for digits and no display | `TYPE`: the other device shows a number, to be typed here. `ASK` when that one has neither a display nor keys |

- `number` always has six digits: print it with `%06u`.
- Answer with the `id` of the question, from the callback or later from any task. `COMPARE` and `ASK` want an answer, and none within 25 s is a no; for `SHOW` and `TYPE` only a no counts.
- For `TYPE` pass each key to `softbr_a2dp_pairing_key` as it is pressed: `'0'` to `'9'` (six at most, zeros in front may be left out), `'\b'` to take the last one back, `'\r'` or `'\n'` for Enter, without which nothing happens. Each gives 25 s for the next one, and 40 s are the limit for them all. When the other device has keys only as well, it is asked for a number too: type the same one on both.
- `DONE` comes once for every question, with `ok` when the device is paired: clear the display.
- `softbr_a2dp_answer_pairing` returns `ESP_ERR_INVALID_STATE` when that question is over, so a yes that comes late never counts for the next one. `softbr_a2dp_set_pairing` returns `ESP_ERR_INVALID_ARG` for a mode other than `AUTO` without a callback.

Only a number, compared or typed, shows that nobody sits between the two devices; see [Security in detail](../../../docs/security.md#pairing).

### `softbr_a2dp_oob_create`, `softbr_a2dp_oob_accept`

```c
#define SOFTBR_A2DP_OOB_BLOCK 120
esp_err_t softbr_a2dp_oob_create(uint8_t *block, size_t size, size_t *len);
esp_err_t softbr_a2dp_oob_accept(const uint8_t *block, size_t len, uint8_t addr[6]);
```

Pairing with a block of data that one device hands the other over NFC, a cable or another radio (Out of Band), for sources, sinks and calls alike. Needs `SOFTBR_OOB`. Bluetooth then checks that it talks to the device that the block came from, so nobody can sit between and nobody is asked; one direction is enough. The library makes and reads the block, which is the standard one (`application/vnd.bluetooth.ep.oob` on an NFC tag); how it travels is up to the application.

```c
uint8_t block[SOFTBR_A2DP_OOB_BLOCK], addr[6];
size_t len;
softbr_a2dp_oob_create(block, sizeof(block), &len);   /* on the one: to the tag, the cable, ... */

if (softbr_a2dp_oob_accept(block, len, addr) == ESP_OK) {   /* on the other */
    softbr_a2dp_connect_addr(addr);
}
```

- A block from `softbr_a2dp_oob_create` is good for one pairing, until a newer one is made or the board restarts. Whoever has it may pair while the board is connectable, even when it is not discoverable and regardless of `softbr_a2dp_set_pairing`. The call computes for about 30 ms, or 200 ms with `SOFTBR_SECURE_CONNECTIONS`, on the task that makes it, which needs 3 KB of free stack. `ESP_ERR_INVALID_SIZE`: `size` is too small. `ESP_ERR_INVALID_STATE`: not initialized, or a pairing uses the last block right now.
- After `softbr_a2dp_oob_accept` that device pairs as the block says or not at all, whichever side connects. When the pairing fails, the block is used up and the device is refused until you pass a new block, or `NULL`, which takes the requirement back: it then pairs without a check as before. A link that breaks off in the middle leaves the block good for the next try. After a restart nothing of this is known. `addr` may be `NULL`. `ESP_ERR_NOT_FOUND`: the block has an address and nothing to check, as on the tag of many headphones; `addr` has it, and the device pairs as ever. `ESP_ERR_NOT_SUPPORTED`: the block is for Secure Connections only, and the build has none. `ESP_ERR_INVALID_ARG`: no such block. `ESP_ERR_INVALID_STATE`: not initialized, or a pairing with that device, or with an earlier block, is under way right now: it would not go by this one.

### `softbr_a2dp_set_security`

```c
typedef enum {
    SOFTBR_A2DP_SECURITY_ENCRYPTED = 0,
    SOFTBR_A2DP_SECURITY_CHECKED,
    SOFTBR_A2DP_SECURITY_SECURE,
} softbr_a2dp_security_t;
esp_err_t softbr_a2dp_set_security(softbr_a2dp_security_t level);
```

What a device has to prove, for sources, sinks and calls alike. Needs `SOFTBR_PAIRING_CONFIRM` or `SOFTBR_OOB`.

| Level | A link needs |
|---|---|
| `ENCRYPTED` (the default) | encryption, after any kind of pairing |
| `CHECKED` | encryption, and a pairing that showed that nobody sits between: a number compared on both devices or typed on one (`softbr_a2dp_set_pairing` with `_DISPLAY` or `_KEYBOARD`), or data passed another way (`softbr_a2dp_oob_create`, `softbr_a2dp_oob_accept`) |
| `SECURE` | the same with Secure Connections, so P-256 and AES-CCM (`SOFTBR_SECURE_CONNECTIONS`) |

- A device that cannot do what the level asks for is refused before anybody is asked anything, and the link ends; when the board made the connection, that call returns `ESP_FAIL`. That goes for most headphones, which have neither a display nor keys, unless they come with a block of data; and for everything from before Bluetooth 2.1.
- The level counts for links that begin from now on: call it before the init functions, or while nothing is connected. It is not stored.
- A device that paired with less before is a new one for a higher level: it has to pair again, and the board has to be discoverable for that or make the connection. The old bond stays until then, for the day the level is lower again. `checked` and `secure` in `softbr_a2dp_bonds` say what each bond is worth. Bonds from version 0.2 count as not checked.
- At every level, including the default: when the board connects to a device whose pairing was checked and that device reports it has lost the key, they pair again only with a check. Another device could be using the same address. If it cannot do that any more, `softbr_a2dp_forget` comes first. A device that makes the connection itself pairs as any other while the board is discoverable. After a pairing that was checked, a second one on the same link has to be checked too.
- With `SOFTBR_INCOMING` (on by default) the other device's address decides whether packets with a MIC fit. An ESP32-C6 does not offer Secure Connections to about one device in sixteen that connects to it, unless the level is `SECURE` or the stored key was made with P-256. An ESP32-C3 or S3 offers it only to about one device in ten. With `SECURE` it refuses the others when they connect, and has Secure Connections with them when it connects itself. Without `SOFTBR_INCOMING` there is no such limit. Switching `SOFTBR_SECURE_CONNECTIONS` on or off changes the board's Classic address, so devices paired before must pair again.
- `ESP_ERR_NOT_SUPPORTED`: `SECURE` in a build without `SOFTBR_SECURE_CONNECTIONS`. `ESP_ERR_INVALID_ARG`: no such level.

### `softbr_a2dp_set_sniff`, `softbr_a2dp_sniff_interval`

```c
esp_err_t softbr_a2dp_set_sniff(uint32_t after_ms, uint16_t interval_ms);
uint16_t softbr_a2dp_sniff_interval(void);
```

Sniff mode: while nothing plays, the two devices meet only every so often and both radios are off in between. Needs `SOFTBR_SNIFF`. A request from the other device is accepted automatically unless something plays, without calling this function. With `after_ms` set, the library requests Sniff mode itself after that long without traffic, to meet every `interval_ms` (8 to 1000; 500 is common); `(0, 0)`, the default, does not ask. Music or a call ends it by itself. What is sent meanwhile waits for the next meeting. May be called before the init functions. `ESP_ERR_INVALID_ARG`: the interval.

`softbr_a2dp_sniff_interval` returns the interval of the link now in ms, `0` when it is not in Sniff mode. It can be shorter than asked for: a short supervision timeout shortens it.

### `softbr_a2dp_bonds`

```c
int softbr_a2dp_bonds(softbr_a2dp_bond_t *out, int max_out);
```

Lists remembered (paired) devices, ordered most recently used first. Up to 4 bonds are kept; pairing a fifth device evicts the least recently used one. `checked` says that the pairing showed who is at the other end, `secure` that it was one with Secure Connections (`softbr_a2dp_set_security`).

Parameters:
- `out`: Destination array.
- `max_out`: Maximum number of entries to write (capped at `4`).

Return values:
- Number of entries written (`0..4`). Returns `0` if not initialized, `out` is `NULL`, or `max_out <= 0`.

### `softbr_a2dp_forget`

```c
esp_err_t softbr_a2dp_forget(const uint8_t addr[6]);
```

Removes one paired device from the bond list, clears the active LMP link key if it matches the current peer, and waits up to 2000 ms for the NVS flush task to persist the change.

Parameters:
- `addr`: 6-byte little-endian BD_ADDR to remove.

Return values:
- `ESP_OK`: Bond removed.
- `ESP_ERR_NOT_FOUND`: `addr` was not in the bond list.
- `ESP_ERR_INVALID_STATE`: Library is not initialized, or `addr` is `NULL`.

### `softbr_a2dp_forget_all`

```c
esp_err_t softbr_a2dp_forget_all(void);
```

Clears all remembered bonds and the active LMP link key, erases the stored NVS entry if persistence is enabled, and waits up to 2000 ms for the NVS flush task.

Return values:
- `ESP_OK`: All bonds cleared.
- `ESP_ERR_INVALID_STATE`: Library is not initialized.

### `softbr_a2dp_diag_text`

```c
size_t softbr_a2dp_diag_text(char *out, size_t size);
```

Formats port statistics, link and media counters, per-channel response map (`0..78`), and the last link's LMP and L2CAP traces into `out` as NUL-terminated text for logs and bug reports. Before initialization, writes only the port statistics line. Full output with populated LMP and L2CAP traces can require around 6 KB; output is truncated to fit `size`.

Parameters:
- `out`: Destination buffer.
- `size`: Size of `out` in bytes.

Return values:
- Number of characters written, excluding the terminating NUL (`0..size - 1`). Returns `0` if `out` is `NULL` or `size == 0`.

## Player (`softbr_a2dp.h`)

What a car radio or a speaker with a display shows of a source. The functions may be called at any time, before a connection too. Without any of them the device sees a player without a track, playing while the stream runs. They need `SOFTBR_TRACK_INFO` and return `ESP_ERR_NO_MEM` when there is no memory for the player (about 0.5 KB, taken with the first call), `ESP_ERR_INVALID_ARG` for a value out of range.

| Function | |
|---|---|
| `softbr_a2dp_set_track(track)` | Another track, from its start: `title`, `artist`, `album`, `genre` (UTF-8, copied, cut at 127 bytes, the genre at 31, or at 16 with `SOFTBR_COVER_ART`), `track` of `tracks`, `duration_ms`; `NULL`: none. |
| `softbr_a2dp_set_play_status(status, position_ms)` | `SOFTBR_A2DP_PLAY_AUTO` (from the start): playing or paused as the stream is. Or stopped, playing, paused, seeking. A position is a jump there; `SOFTBR_A2DP_POSITION_KEEP`: none. The position then runs by itself. |
| `softbr_a2dp_set_player_mode(mode, value, allowed)` | The player has this mode (equalizer, repeat, shuffle, scan), at `value`, and takes the values of `allowed` (bit n: value n). The device can then ask for another one: `SOFTBR_A2DP_EVT_PLAYER_MODE`. |
| `softbr_a2dp_set_battery(level)` | The battery of this board: normal, low, critical, external power, full. |

### Folders and tracks

With `SOFTBR_BROWSING` on, a device that can browse, such as a car radio, goes through the application's library and picks what to play. The library stays in the application: the device's questions become calls to `count`, `item` and `play`, and nothing of it is copied.

```c
static uint32_t count(void *ctx, uint64_t folder)
{
    return folder == SOFTBR_A2DP_FOLDER_ROOT ? n_albums : folder <= n_albums ? albums[folder - 1].n_tracks : 0;
}

static bool item(void *ctx, uint64_t folder, uint32_t i, softbr_a2dp_item_t *out)
{
    if (folder == SOFTBR_A2DP_FOLDER_ROOT) {
        out->uid = i + 1; /* the folder's number: count() and item() get it back */
        out->folder = true;
        out->name = albums[i].title;
        return true;
    }
    const track_t *t = &albums[folder - 1].tracks[i];
    out->uid = t->id; /* its own in the whole library, folders included, and never 0 */
    out->name = t->title;
    out->artist = t->artist;
    out->album = albums[folder - 1].title;
    out->duration_ms = t->ms;
    return true;
}

static bool play(void *ctx, uint64_t uid)
{
    return xQueueSend(player_queue, &uid, 0) == pdTRUE; /* the player's task does the rest */
}

const softbr_a2dp_library_t library = { .name = "My player", .count = count, .item = item, .play = play };
softbr_a2dp_set_library(&library); /* before a device connects: it asks for what there is at the start */
```

- `softbr_a2dp_set_library` copies the struct, not the name and the texts, and takes `NULL` for no library. It waits for the host's task: call it from a task of your own (`ESP_ERR_INVALID_STATE` in a callback). `ESP_ERR_TIMEOUT`: an application callback blocked that task, and the previous library stays active.

- The calls come from the host's task, and the link waits for them: answer from memory within a few ms. Reading a file or a directory there is too slow; load the names first.
- `softbr_a2dp_library_changed()` after any change of the library. Numbers that a device still has from before are refused then, and it asks again. `softbr_a2dp_playing_list_changed()` when only the list that plays is another one: numbers stay good, and the device asks for that list alone.
- Two more callbacks, both may be left out. `search(ctx, folder, text)` looks for text (UTF-8, up to 127 bytes) in a folder and all subfolders, returning how many items match. `count` and `item` are then queried for those matches with `SOFTBR_A2DP_FOLDER_RESULTS` until the next search. The link waits for it like for the others: go through names in memory, not through files. `add(ctx, uid)` puts an item into the list that plays: note it, return `true`, and call `softbr_a2dp_playing_list_changed()` when it is there; `false` means that the list is full. Without them the device is told that this player has neither.
- `uid` in `softbr_a2dp_track_t` tells the device which item of the library is playing.
- While music plays, answers go in the gaps it leaves, so that browsing does not cost sound quality: about 20 to 30 items a second, and about 180 a second when nothing plays.
- `SOFTBR_A2DP_FOLDER_NOW_PLAYING` is the list that is playing; `count` returns 0 for it when there is none.

### The picture of the track

With `SOFTBR_COVER_ART` on, a car radio or a speaker with a display shows the picture of the track that plays (AVRCP cover art). It takes a JPEG as it is; devices expect 200 x 200 pixels and 10 to 20 KB.

```c
extern const uint8_t cover_start[] asm("_binary_cover_jpg_start"), cover_end[] asm("_binary_cover_jpg_end");

softbr_a2dp_set_cover(cover_start, cover_end - cover_start, 200, 200); /* first the picture */
softbr_a2dp_set_track(&track);                                         /* then its track: the device asks now */
```

- The bytes are not copied: they stay as they are until a later `softbr_a2dp_set_cover` has returned `ESP_OK`; after an error the old picture is still read. A length of 0 is a track without a picture; without a call the next track keeps the picture of the last one.
- The music goes first: the picture goes in the gaps it leaves. 15 KB took under a second while nothing played and 3 to 7 s under music (two boards, 2026-12-24), so a small file is worth it: 200 x 200 pixels need 5 to 15 KB.
- This is the picture of the track that plays. The tracks of a library can have theirs too:

### The pictures of the library's tracks

With both options on, a device that shows the library can show a picture next to each track. An item says which one it has, by a number of the application's own, and the bytes are asked for later, when the device wants them:

```c
out->picture = albums[folder - 1].number; /* in item(): 1 to 4,999,999, 0 for none; tracks can share one */

static size_t picture(void *ctx, uint32_t number, size_t at, void *to, size_t room, softbr_a2dp_picture_t *out)
{
    const album_t *a = album_by_number(number);
    if (!a) {
        return 0; /* out->len stays 0: there is no such picture */
    }
    *out = (softbr_a2dp_picture_t){ .len = a->jpeg_len, .width = 200, .height = 200 };
    const size_t n = at < a->jpeg_len ? a->jpeg_len - at : 0, take = n < room ? n : room;
    memcpy(to, a->jpeg + at, take); /* or a read of so many bytes from an open file */
    return take;
}
```

- The bytes are read in chunks of about 600 at a time, so the picture does not have to fit in RAM. The call is made from the host's task like the others: a read from a file that is open is fine, opening one on a slow card is better done before.
- Another picture gets another number: devices keep the pictures they have. The length must stay the same from the first piece to the last, or else the device is told that the picture is gone.
- Folders have no pictures (the profile has none for them).

## Sink (`softbr_a2dp_sink.h`)

Public header: `components/softbr_a2dp/include/softbr_a2dp_sink.h`; its comments are the full reference. The library is a source or a sink for a boot: `softbr_a2dp_sink_init` after `softbr_a2dp_init` (or the other way round), or after `softbr_voice_init`, returns `ESP_ERR_INVALID_STATE`. Calls next to either: `softbr_voice_init` after it (`softbr_voice.h`). `softbr_a2dp_bonds`, `softbr_a2dp_forget`, `softbr_a2dp_forget_all` and `softbr_a2dp_diag_text` work in both source and sink roles.

### `softbr_a2dp_sink_config_t`

Initialized with `SOFTBR_A2DP_SINK_CONFIG_DEFAULT()`.

| Field | Default | Description |
|---|---|---|
| `device_name`, `legacy_pin`, `store_bonds` | `"BareTooth sink"`, `"0000"`, `true` | As for the source. |
| `class_of_device` | `0` | `0` is `0x240414`: audio, rendering, loudspeaker. |
| `max_bitpool` | `53` | The largest SBC bitpool offered, `53..250`. |
| `scms_t` | `false` | Offer SCMS-T content protection. |
| `buffer_ms` | `150` | Target of the jitter buffer, `40..500` ms. 47 KB of RAM at the default. |
| `max_correction_ppm` | `1000` | Limit of the drift correction. |
| `output_delay_ms` | `0` | What the application still buffers after the PCM callback; added to the delay reported to the source. |
| `volume` | `100` | Volume at the start, `0..127`. A source with absolute volume sets it. |
| `volume_cap_db` | `0` | Level at full volume, `0` (full scale) to `-60` dB. |
| `outputs` | `0` | `SOFTBR_A2DP_SINK_OUT_I2S`, `SOFTBR_A2DP_SINK_OUT_USB`, both, or `0` for the PCM callback only. |
| `i2s` | pins `-1` | `bclk`, `ws`, `dout`, optional `mclk` and amplifier `enable` pin, `enable_low` for an active-low one. |
| `pcm_cb_paces` | `false` | Without I2S: the PCM callback blocks until its own output has room, and is the output's clock. Otherwise the system timer is. |

### Functions

| Function | |
|---|---|
| `softbr_a2dp_sink_init(cfg)` | Starts the radio, the host and the outputs. Neither discoverable nor connectable yet. |
| `softbr_a2dp_sink_set_event_cb(cb, ctx)` | Events: state, stream configured, volume set by the source, play status, track, position, player mode, the source's battery. |
| `softbr_a2dp_sink_set_pcm_cb(cb, ctx)` | 256 frames of 16-bit stereo at a time, after the jitter buffer, the drift correction and the volume. |
| `softbr_a2dp_sink_set_sbc_cb(cb, ctx)` | The SBC frames as received instead, without decoding. |
| `softbr_a2dp_sink_set_scan(discoverable, connectable)` | Whether a phone can find and connect to the board. A new device can pair only while `discoverable` is on; `(false, true)` lets known devices back in and nobody else. See [`docs/peripheral-role.md`](../../../docs/peripheral-role.md) for per-chip support. |
| `softbr_a2dp_sink_connect_addr(addr)`, `softbr_a2dp_sink_connect_last()` | Page a source and open its stream; block up to about 30 s. |
| `softbr_a2dp_sink_disconnect()` | As `softbr_a2dp_disconnect()`, which also says what not to hold meanwhile. |
| `softbr_a2dp_sink_start()`, `softbr_a2dp_sink_suspend()` | Start and pause the stream from this side. |
| `softbr_a2dp_sink_key(key)` | A key for the source's player. Fast forward and rewind stay pressed until called again with `SOFTBR_A2DP_KEY_RELEASED` added. |
| `softbr_a2dp_sink_set_player_mode(mode, value)` | Asks the source's player for another repeat, shuffle or the like. |
| `softbr_a2dp_sink_set_battery(level)` | The battery status of this board, reported to the source. |
| `softbr_a2dp_sink_set_volume(v)`, `softbr_a2dp_sink_get_volume()` | `0..127`; sent to a source that follows it. |
| `softbr_a2dp_sink_set_output_delay(ms)` | `output_delay_ms` while running. |
| `softbr_a2dp_sink_get_track(out)` | Title, artist, album, genre, number, duration, position, play status, modes. 440 bytes: not on a small stack. |
| `softbr_a2dp_sink_get_status(out)` | State, format, volume, packets and losses, the buffer's average fill, the drift correction, underruns. |

### The pictures of the source's tracks

With `SOFTBR_COVER_ART` on, a sink with a display gets the thumbnail of every track that has one, a JPEG of 200 x 200 pixels (`softbr_a2dp_sink_set_cover_cb`, before `softbr_a2dp_sink_init`). Not every phone gives pictures away, and some do so only for a few of their music apps.

```c
static uint8_t jpeg[40000];
static size_t have;

static void cover(const softbr_a2dp_cover_event_t *e, void *ctx) /* from the host's task: copy and return */
{
    if (e->id == SOFTBR_A2DP_COVER_BEGIN) {
        have = 0; /* e->total is its length, or 0 when the phone does not say */
    } else if (e->id == SOFTBR_A2DP_COVER_DATA && e->len <= sizeof(jpeg) - have) {
        memcpy(jpeg + have, e->data, e->len);
        have += e->len;
    } else if (e->id == SOFTBR_A2DP_COVER_END && e->err == ESP_OK) {
        xTaskNotifyGive(display_task); /* all of it is there */
    }
}
```

`SOFTBR_A2DP_COVER_END` with an error means that what came is of no use; with `ESP_ERR_INVALID_STATE` another track plays, whose picture comes next. `SOFTBR_A2DP_COVER_NONE`: the track that plays has no picture. The first picture comes some seconds after the connection.

`e->picture` is 0 for the picture of the track that plays. With browsing on as well there are also those of the items of a list, see below.

### Browsing the source's player

With `SOFTBR_BROWSING` on, a sink with a display can show the folders and tracks of the phone's player. Not every phone lets others browse, and some do so only for a few of their music apps.

| Function | Answer | |
|---|---|---|
| `softbr_a2dp_sink_set_browse_cb(cb, ctx)` | | Where the answers go. Called from the host's task: copy and return. The next request may be made there. |
| `softbr_a2dp_sink_browse_open()` | `_OPENED` | Opens the player that plays, or else the first that can be browsed. |
| `softbr_a2dp_sink_browse_list(in, first, count)` | `_ITEM` each, then `_LISTED` | Items of the folder (`in` is `SOFTBR_A2DP_IN_FOLDER`), of the list that plays (`_IN_PLAYING`) or of what the last search has found (`_IN_RESULTS`). |
| `softbr_a2dp_sink_browse_enter(folder)`, `softbr_a2dp_sink_browse_leave()` | `_MOVED` | Into a folder of the current one, and back up. |
| `softbr_a2dp_sink_browse_play(in, uid)` | `_PLAYS` | Plays an item. |
| `softbr_a2dp_sink_browse_search(text)` | `_FOUND` | Looks for a text in the folder and all below it; `value` is how many there are to list. How it matches is up to the player. The results count until the player goes to another folder. |
| `softbr_a2dp_sink_browse_add(in, uid)` | `_ADDED` | Puts an item into the list that plays. |

One request at a time: another one before the answer returns `ESP_ERR_INVALID_STATE`. An answer always comes: with `ESP_ERR_TIMEOUT` when the phone has said nothing for about 10 s. `SOFTBR_A2DP_BROWSE_CHANGED` comes by itself; after a change of the library (value 0), open it again. Not every player can search or add: `ESP_ERR_NOT_SUPPORTED`. `ESP_ERR_INVALID_STATE` in an answer means the results are no longer valid; `ESP_ERR_NO_MEM` means the list is full.

```c
static void browse(const softbr_a2dp_browse_event_t *e, void *ctx)
{
    if (e->err != ESP_OK) {
        return; /* e->err says why */
    }
    if (e->id == SOFTBR_A2DP_BROWSE_OPENED || e->id == SOFTBR_A2DP_BROWSE_MOVED) {
        softbr_a2dp_sink_browse_list(SOFTBR_A2DP_IN_FOLDER, 0, 20); /* the first 20 of e->value items */
    } else if (e->id == SOFTBR_A2DP_BROWSE_ITEM) {
        printf("%s %s\n", e->item->folder ? "folder" : "track ", e->item->name ? e->item->name : "");
    }
}
```

With `SOFTBR_COVER_ART` on too, a track of a list can have a picture: `e->item->picture` is its number, 0 when there is none. `softbr_a2dp_sink_browse_picture(number)` asks for it, and it comes to the callback for pictures (`softbr_a2dp_sink_set_cover_cb`) with that number in `picture`, always with a `_END` or a `_NONE` at last.

- One at a time: another request before that returns `ESP_ERR_INVALID_STATE`; the next one may be made in the callback at the end of the last. Between them come the pictures of the tracks that play, never two at once.
- Tracks of one album often have the same number: ask once and keep the picture.
- The numbers are there once the channel for the pictures is, some seconds after the connection. A list from before that has none: ask for it again after the first event of the cover callback.
