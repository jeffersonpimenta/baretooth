# Features and memory

What you can leave out of the library to save flash, and how to make it use less RAM.

## Features

Everything but browsing, pictures, the role switch and AAC is built in unless you turn it off, in `idf.py menuconfig`
under "BareTooth" > "Features" or, with PlatformIO, with `-DSOFTBR_WITH_...=0` in `build_flags`. The functions of a
feature that is off do not exist, so an application that calls one fails to link instead of failing at run time.

The savings are flash on an ESP32-C3 with ESP-IDF v5.5.5 at the examples' settings, one feature at a time; on other
chips and in other combinations they differ somewhat.

| Kconfig option | PlatformIO macro | What goes when it is off | Saves about |
|---|---|---|---|
| `SOFTBR_A2DP_SOURCE` | `SOFTBR_WITH_SOURCE` | playing to headphones and speakers | not measured alone |
| `SOFTBR_A2DP_SINK` | `SOFTBR_WITH_SINK` | being a speaker | 5.7 KB in an application that does not use it (the linker drops the rest) |
| `SOFTBR_VOICE` | `SOFTBR_WITH_VOICE` | calls | 20.0 KB in an application that does not use it |
| `SOFTBR_VOICE_HANDS_FREE` | `SOFTBR_WITH_HANDS_FREE` | the hands-free unit and headset | 5.5 KB |
| `SOFTBR_VOICE_GATEWAY` | `SOFTBR_WITH_GATEWAY` | the audio gateway | 4.9 KB |
| `SOFTBR_VOICE_MSBC` | `SOFTBR_WITH_MSBC` | wideband speech; calls use CVSD | 23.5 KB |
| `SOFTBR_VOICE_CALL_OPTIONS` | `SOFTBR_WITH_CALL_OPTIONS` | a second call, a call on hold instead of answered, touch tones, voice recognition and what it hears and says, battery levels, the network's name | 18.9 KB |
| `SOFTBR_INCOMING` | `SOFTBR_WITH_INCOMING` | being found and connected to: headphones that connect back by themselves do not get through | 24.9 KB |
| `SOFTBR_SCAN` | `SOFTBR_WITH_SCAN` | searching: connect by address or to the device used last | 6.6 KB |
| `SOFTBR_EIR` | `SOFTBR_WITH_EIR` | names and services while searching: `softbr_a2dp_scan` then asks each audio device for its name, about a second each | 4.0 KB |
| `SOFTBR_PAIRING_CONFIRM` | `SOFTBR_WITH_PAIRING_CONFIRM` | asking a person before a new device pairs (`softbr_a2dp_set_pairing`) | 4.8 KB |
| `SOFTBR_SNIFF` | `SOFTBR_WITH_SNIFF` | Sniff mode, in which an idle link rests between short meetings (`softbr_a2dp_set_sniff`): a device that asks for it is refused | 11.5 KB |
| `SOFTBR_BONDS` | `SOFTBR_WITH_BONDS` | pairings kept over a restart | 4.5 KB, and 2.5 KB of RAM |
| `SOFTBR_PIN` | `SOFTBR_WITH_PIN` | devices from before Bluetooth 2.1 | 1.1 KB |
| `SOFTBR_HOP_MAP` | `SOFTBR_WITH_HOP_MAP` | leaving out channels a Wi-Fi network blocks | 1.2 KB |
| `SOFTBR_AVRCP` | `SOFTBR_WITH_AVRCP` | buttons, shared volume, track information | 13.2 KB as a source, 13.8 KB as a sink |
| `SOFTBR_TRACK_INFO` | `SOFTBR_WITH_TRACK_INFO` | titles, position, repeat and shuffle, battery | 7.1 KB as a source, 6.6 KB as a sink |
| `SOFTBR_SBC_INPUT` | `SOFTBR_WITH_SBC_INPUT` | `softbr_a2dp_write_sbc` | 4.1 KB |
| `SOFTBR_32K` | `SOFTBR_WITH_32K` | 32 kHz streams | 0.7 KB |
| `SOFTBR_I2S` | `SOFTBR_WITH_I2S` | I2S output of the sink and voice | 31.9 KB (ESP-IDF's driver) |
| `SOFTBR_USB_PCM` | `SOFTBR_WITH_USB_PCM` | received sound over USB | 10.2 KB |
| `SOFTBR_DIAG` | `SOFTBR_WITH_DIAG` | `softbr_a2dp_diag_text` | 5.0 KB |
| `SOFTBR_AAC` (off) | `SOFTBR_WITH_AAC` | on: `softbr_a2dp_write_aac` | costs 11.3 KB |
| `SOFTBR_BROWSING` (off) | `SOFTBR_WITH_BROWSING` | on: folders and tracks, shown by a source (`softbr_a2dp_set_library`) or browsed by a sink (`softbr_a2dp_sink_browse_open`); needs `SOFTBR_TRACK_INFO` | costs 18.4 KB as a source or as a sink, and 2.0 KB of RAM |
| `SOFTBR_COVER_ART` (off) | `SOFTBR_WITH_COVER_ART` | on: the picture of the track that plays, given by a source (`softbr_a2dp_set_cover`) or received by a sink (`softbr_a2dp_sink_set_cover_cb`), and with `SOFTBR_BROWSING` the pictures of a library's tracks (`softbr_a2dp_sink_browse_picture`); needs `SOFTBR_TRACK_INFO` | costs 12.3 KB as a source, 12.2 KB as a sink, and 1.4 KB of RAM; 8.8 KB on top of browsing, which uses the same kind of channel |
| `SOFTBR_ROLE_SWITCH` (off) | `SOFTBR_WITH_ROLE_SWITCH` | on: swapping central and peripheral | costs 7.6 KB |
| `SOFTBR_OOB` (off) | `SOFTBR_WITH_OOB` | on: pairing with a block of data that goes over NFC, a cable or another radio (`softbr_a2dp_oob_create`, `softbr_a2dp_oob_accept`) | costs 3.0 KB |
| `SOFTBR_SECURE_CONNECTIONS` (off) | `SOFTBR_WITH_SECURE_CONNECTIONS` | on: pairing with P-256 and encryption with AES-CCM, with devices that have them too (`secure` in the status); switching this on or off changes the board's Classic address, so devices paired before must pair again | costs 13.1 KB |

A program that uses every feature that is on by default takes 734,096 bytes on the C3, one with the least 499,520.
`test/features` is that program; it must link with any selection.

## AAC

This library has no AAC encoder. With `SOFTBR_AAC` on, AAC-LC from a file goes to headphones that take AAC as it is,
without being decoded and encoded again (`softbr_a2dp_use_aac`, `softbr_a2dp_write_aac`; `examples/a2dp_aac` plays
`.m4a`, `.m4b` and `.aac`).

- The file's bitrate is what the link has to carry. SBC gets smaller when the link is weak; an AAC file cannot, and
  frames that do not get through in time are left out. `softbr_a2dp_aac_link_load` says how many packets a second a file
  needs: about 73 at 64 kbit/s, 99 at 96 and 121 at 128 (44.1 kHz).
- Use 96 kbit/s or less. A C3 played 96 kbit/s to a pair of headphones without losing a frame, with little to spare.
- Not every pair of headphones takes AAC: `softbr_a2dp_use_aac` then returns `ESP_ERR_NOT_SUPPORTED` and the stream
  stays SBC.

## Memory

"BareTooth" > "Memory" has three settings: standard, low and custom (each size by itself). With PlatformIO,
`-DSOFTBR_MEMORY_LOW=1`, or the macros below one by one.

| Macro | Standard | Low | What a smaller one costs |
|---|---|---|---|
| `BTC_PCM_RING_FRAMES` | `8192` (186 ms) | `1024` (23 ms), or `3328` with AAC | the application may be away for a shorter time between two writes, unless `BTC_MEDIA_AHEAD_MS` makes up for it |
| `BTC_MEDIA_QUEUE_DEPTH` | `32` | `16` | a shorter silence of the headphones is covered before sound is lost: at least 139 ms instead of 279 |
| `BTC_MEDIA_AHEAD_MS` | `0` | `100` | sound that waits in the media queue already encoded, at a sixth of the memory. It is on in the low setting, so that the small PCM ring is enough; a pause drops up to this much |
| `BTC_RX_RING_BYTES` | `16384` | `2048`, or `10240` with the sink or voice | a sink can lose packets while the host is busy |
| `BR_ACL_TX_CREDITS` | `12` | `8` | packets (680 bytes each) that the radio part holds: 4 are for signalling, the rest for music. With 8 the host's task has at least 35 ms to hand over the next one |
| `BR_HOT_IN_IRAM` | `1` | `0` | 5.5 KB of the radio part's code run from flash. On a C3 or S3 each packet then goes out up to 1.25 ms later, which can cost a step of the bitrate on a busy chip; a C6 needs 5 to 6 points more of its processor |
| `BR_E0_START_IN_IRAM` | `1` | `0` | 1.3 KB of the encryption run from flash, so the interrupt cannot make a key stream that the task was too late for. The packet comes again |
| `BTC_LMP_TRACE`, `BTC_UPPER_TRACE` | `64` | `4` | `softbr_a2dp_diag_text` shows less of what went before |
| `BTC_MAX_SCAN_DEVICES` | `24` | `8` | a search keeps fewer devices |
| `SOFTBR_C3_EVT_Q_LEN` | `16` | `10` | nothing with the two TX/RX pairs in use, which have at most 4 events in flight (C3/S3) |
| `BTC_EVT_STACK`, `BTC_SBC_STACK` | `12288` | `8192` | less room for your callbacks, which run on these tasks |

Static RAM with every feature on: 11.0 KB on a C3 and 12.6 KB on a C6, with either setting. Low also gives about 7 KB of
instruction RAM back. The ring, the queues and the stacks are on the heap and come on top of that. The low setting has
streamed for a minute each way between a C3 and a C6 without losing a packet; it has not been tried with headphones or
on an S3. The line "stack never used" of `softbr_a2dp_diag_text` shows what the tasks need in your application; the
other stacks can be set as well (`SOFTBR_RW_ENG_STACK` 6144, `SOFTBR_A2DP_EVT_STACK` 3072, `SBR_STORE_STACK` 3072 while
writing pairings, `SOFTBR_A2DP_SINK_OUT_STACK` 4096).

On a C3 or S3, code of Espressif's Bluetooth controller that only BLE needs runs from flash instead of RAM
(`SOFTBR_BLE_CODE_IN_FLASH`, on by default): 17 KB more heap. Turn it off for an application that also uses BLE at
another time. PlatformIO does not read the component's linker rules, so there it takes a line in `platformio.ini`:
`extra_scripts = post:<path of this library>/tools/pio_ble_to_flash.py`.
