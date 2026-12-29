# Security in detail

What an attacker in radio range could try, and what the library does about it. For a short version and how to report a
problem, see [SECURITY.md](../SECURITY.md).

## What the library reads from strangers

This library parses over-the-air Bluetooth Classic packets (baseband, FHS, LMP, L2CAP, SDP, AVDTP, AVRCP, RFCOMM,
HFP/HSP and SBC) from any Classic device in radio range during inquiry, paging, or while discoverable or connectable
(`components/softbr_a2dp/third_party/softbr/`, `components/softbr_a2dp/src/`).

## Pairing

Code: `btc_lmp.cpp`

Unless the application asks for more, Secure Simple Pairing uses P-192 ECDH (P-256 with `SOFTBR_SECURE_CONNECTIONS` and
a device that has it too) with `NoInputNoOutput` (Just Works, no man-in-the-middle check).

On a board with a display, `softbr_a2dp_set_pairing(SOFTBR_A2DP_PAIRING_DISPLAY, ...)` adds the check: both devices show
the same six digits. On one with keys and no display, `SOFTBR_A2DP_PAIRING_KEYBOARD` adds it: a person types the digits
that the other device shows.

The check cannot help with a device that says it has no display, or that it is from before 2.1, and an attacker's device
can claim either in place of one that has a display. The callback then gets `SOFTBR_A2DP_PAIRING_ASK`, or, when the
board makes the connection, no question at all.

An application that wants only checked pairings says so with `softbr_a2dp_set_security(SOFTBR_A2DP_SECURITY_CHECKED)`:
such devices are then refused, on connections either side makes, and a bond from an unchecked pairing is not used.

With data passed another way (`SOFTBR_OOB`) the check needs neither display nor keys. It is only as safe as the way the
data travels: whoever reads the block may pair, also while the board is not discoverable, until it is used, replaced or
the board restarts. A pairing that fails uses it up too, so anybody near can make it useless by saying that they have
it. That is a nuisance, but it lets nobody in. When the pairing with a block that was taken in fails, the device is
refused until the application gets a new block or takes the demand back (`softbr_a2dp_oob_accept(NULL, 0, NULL)`).

Peers without SSP fall back to legacy Bluetooth 2.0 PIN pairing (default `"0000"`, retrying `"1234"`); `SOFTBR_PIN` off
refuses it. A peer that has SSP cannot ask for the PIN instead (up to 0.2.0 it could).

## A device that says it lost the key

Code: `btc_lmp.cpp`

When this board makes the connection and the other side has no link key or the wrong one, the board pairs again by
itself, so that headphones that were reset still work. A device that fakes the address of known headphones can use this
to take their place, get the audio (in a call, the microphone) and replace the stored bond.

When the other side makes the connection, the same happens only while the board is discoverable; otherwise the link ends
and the stored bond stays as it was. That is for bonds from a pairing that checked nothing.

With one that was checked (a number compared or typed, or data passed another way), a connection that this board makes
ends in the old key, in another checked pairing, or not at all. `softbr_a2dp_bonds` says which bonds were checked, and
`softbr_a2dp_forget` is the way for a device that was reset and cannot do it any more.

While the board is discoverable, a device that connects by itself still replaces its bond as any device can pair then,
unless `softbr_a2dp_set_security` asks for more. Bonds that version 0.2 stored count as unchecked.

Secure Connections does not change this. A bond made with P-256 is not used with a device that now says it has only the
old methods, and on a link that this board opened it does not give way to a pairing that such a device asks for. Still,
a device that says it has the new ones and then fails the check is paired again all the same.

## Links opened by others

Code: `btc_lmp.cpp` and `btc_l2cap_avdtp.cpp`

A device without a bond can pair only while the board is discoverable, and an unencrypted link gets the service records
(SDP) and nothing else: no audio, no AVRCP, no RFCOMM, no voice. While discoverable, pairing asks nobody unless
`softbr_a2dp_set_pairing` was called.

The board has one link: a stranger that connects keeps it busy for about 45 s. After that the board ends a link that is
still unencrypted, and the stranger can connect again.

## Link encryption

Code: `btc_lmp.cpp` and `br_crypto.c`

Links are encrypted with the Classic E0 stream cipher. It is an old cipher with known attacks; treat the audio as
readable by a determined listener. If the library was built with `SOFTBR_SECURE_CONNECTIONS` (off by default) and the
other device has it too, AES-CCM takes its place, which also shows when a packet was changed.

In a build that others can connect to (`SOFTBR_INCOMING`), the other device's address decides whether packets with a MIC
fit ([peripheral-role.md](peripheral-role.md), "Secure Connections"). An ESP32-C6 does not offer Secure Connections to
about one device in sixteen that connects to it, unless the security level is `SOFTBR_A2DP_SECURITY_SECURE` or the
stored key was made with P-256. An ESP32-C3 or S3 offers it only to about one device in ten; at that level it also has
it with the others when it connects to them, and refuses them when they connect.

When the board is the peripheral, the task checks the MIC after the interrupt has already acknowledged the packet by its
CRC (`br_slave.c`). A packet with a right CRC and a wrong MIC is dropped, counts for the key refresh, and is not sent
again. The library insists on Secure Connections only with `softbr_a2dp_set_security(SOFTBR_A2DP_SECURITY_SECURE)`;
`secure` in the status says which one a link has.

AES-CCM is new here, has only run between our own boards, and its AES is written in C with tables, without protection
against somebody who can measure its timing on the same chip.

Keys shorter than 7 bytes are refused (`BTC_LMP_ENC_KEY_MIN`) and the link is dropped, as the Core specification's
answer to CVE-2019-9506 (KNOB) asks.

When another device made the connection, this board does not challenge it itself. That device proves it has the key by
sending something encrypted, so a recording of an earlier session, played back with the same address, clock and random
numbers, can pass for it (it cannot read the answers).

One in 65,536 packets sent at random passes the packet check too: a stranger that sends enough of them while encryption
is starting can make the link count as encrypted. It then keeps the board's only link busy for longer than 45 s, but
what it sends after that is still refused by the same check, so it opens no channel, gets no audio and does not change
the stored bond.

## Encryption that stops

Code: `btc_lmp.cpp` and `btc_l2cap_avdtp.cpp`

The device that made the connection may stop encryption outside a call, as the specification lets it. The channels that
are open then carry nothing until it is on again (audio, commands and volume changes wait for it), and after about 45 s
without it the link is ended. Audio packets the radio already holds at that moment, up to eight, may still go out in
clear.

## Role switch

Code: `btc_lmp.cpp`

The role switch is off by default. When it is enabled (`-DSOFTBR_ROLE_SWITCH=1`), encryption is paused during the
switch, or stopped and started again with a device that cannot pause it. In the meantime, [what is said
above](#encryption-that-stops) about encryption that stops applies.

## Stored bonds

Code: `sbr_store.c`

Link keys are stored in NVS (namespace `softbr_a2dp`); flash encryption is left to the application's ESP-IDF
configuration.
