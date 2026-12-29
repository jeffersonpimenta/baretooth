# Security

## Reporting a problem

Please report security problems privately, with the "Report a vulnerability" button on the Security tab of this repository
(https://github.com/pcider/baretooth/security/advisories/new). Do not open a public issue.

Only the current release on `main` (`0.3.0`, for ESP-IDF v5.5.5) gets security fixes.

## What to know before you use it

- **New devices can pair only while the board can be found** (`set_scan` with discoverable on), and then nobody is asked.
  Turn that on for a short time only, for example after a button press. If your board has a button, a display or keys, let
  a person confirm each pairing (`softbr_a2dp_set_pairing`).
- **Pairings that nobody checked can be faked.** When headphones say that they lost their key, the board pairs with them
  again by itself. A device that copies the address of your headphones can use that to take their place and get the sound,
  or in a call the microphone. This does not work when your board connects to a device whose pairing was checked.
  `softbr_a2dp_set_security(SOFTBR_A2DP_SECURITY_CHECKED)` accepts checked pairings only.
- **Somebody determined can listen in.** The usual encryption of Bluetooth Classic (E0) is old and has known attacks.
  `SOFTBR_SECURE_CONNECTIONS` turns on a newer one for devices that have it too. It is off by default, and so far it has
  only run between our own boards.
- **A stranger can keep the board busy.** The board has one connection. Somebody without a pairing can hold it for about
  45 seconds at a time, but gets no sound.
- **Pairing keys are stored in the board's flash.** Turn on flash encryption in ESP-IDF if somebody could read the chip.

[docs/security.md](docs/security.md) describes all of this in detail, with the cases that are left open.
