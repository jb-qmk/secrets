# Secrets

A QMK Community Module for storing and replaying short strings. Secrets are uploaded over USB Raw HID, stored in EEPROM
and typed using dedicated keycodes. Playback works independently of the upload tool.

> **Warning: a keyboard is not a password manager.** Secrets are stored in plaintext on a device with no
> authentication. Anyone who can touch the keyboard can open a text editor, press `SECRETS_PLAY_1` and read your
> password off the screen. Anyone who takes the keyboard takes the secrets with it. There is no PIN, no lock and no
> encryption.
>
> Do not store banking passwords, master passwords, recovery codes or anything else you cannot afford to lose. If you do
> and money disappears from your account, that is on you. The module comes with no warranty of any kind; see the
> license.
>
> Before you leave the keyboard unattended, lend it, sell it or send it for repair, press `SECRETS_ERASE_ALL`. The worst
> outcome is uploading the secrets again.

## Features

- Four independent slots, each holding up to 16 bytes.
- Persistent storage: 68 bytes of logical EEPROM, plus QMK module metadata.
- Write-only Raw HID protocol with an acknowledgment for successful writes.
- Playback through QMK Send String.
- Individual slot erasure and synchronous emergency erase of all slots.
- Bounds checking for incoming reports and EEPROM data; printable ASCII validation before playback.

## Integration

Requires QMK Community Modules API 1.1.3 or later.

Add the module to the existing `modules` array in `keymap.json`:

```json
{
  "modules": [
    "jbanaszczyk/secrets"
  ]
}
```

Forward Raw HID reports to the module. Put the handler in any `.c` file of your keymap or userspace, or call
`secrets_raw_hid_receive()` from an existing `raw_hid_receive()` dispatcher:

```c
#ifdef COMMUNITY_MODULE_SECRETS_ENABLE
#include "secrets.h"

void raw_hid_receive(uint8_t *data, uint8_t length) {
    secrets_raw_hid_receive(data, length);
}
#endif
```

The module declares its Raw HID and Send String dependencies, so the Raw HID feature is enabled automatically. Raw HID
is the only transport required: VIA is not needed. If VIA is enabled in your build, it uses the same Raw HID channel, so
`raw_hid_receive()` has to be a shared dispatcher.

## Keycodes

| Keycode             | Alias     | Action                                  |
|---------------------|-----------|-----------------------------------------|
| `SECRETS_PLAY_1`    | `SEC_1`   | Play slot 1                             |
| `SECRETS_PLAY_2`    | `SEC_2`   | Play slot 2                             |
| `SECRETS_PLAY_3`    | `SEC_3`   | Play slot 3                             |
| `SECRETS_PLAY_4`    | `SEC_4`   | Play slot 4                             |
| `SECRETS_ERASE_ALL` | `SEC_CLR` | Erase all slots immediately on key-down |

Playback does not append Enter. Empty or invalid slots produce no keystrokes.

When using Dynamic Macros, exclude these keycodes from recording, so that a macro can never replay a secret or an erase:

```c
bool dynamic_macro_valid_key_user(uint16_t keycode, keyrecord_t *record) {
    return !secrets_is_keycode(keycode);
}
```

## Configuration

| Option               | Default | Meaning                                 |
|----------------------|---------|-----------------------------------------|
| `SECRETS_SLOT_COUNT` | 4       | Number of slots, fixed (see below)      |
| `SECRETS_MAX_LENGTH` | 16      | Maximum secret length in bytes, 1 to 26 |

Both are set in the module's `config.h`. The slot count is tied to the four `SECRETS_PLAY_*` keycodes and the build
fails for any other value; changing it means adding keycodes in `qmk_module.json` and in `secrets.c`. A secret travels
in a single 32-byte Raw HID report with a 6-byte header, which caps the length at 26 bytes; the build fails above that.
Changing either value changes the EEPROM layout, so re-upload the secrets afterwards, and keep `MAX_SECRET_LENGTH` and
`SLOT_COUNT` in `upload.py` in sync.

## Upload tool

Install the Python `hidapi` package into the environment used to run the uploader:

```sh
python -m pip install hidapi
```

Run the following examples from `modules/jbanaszczyk/secrets/tools/`. Connect the keyboard via USB and select Cable
mode.

| Keyboard              | VID      | PID      |
|-----------------------|----------|----------|
| Keychron K1 Version 6 | `0x3434` | `0x0D10` |
| Keychron K1 Pro       | `0x3434` | `0x0210` |

The uploader accepts `--slot` (1–4), `--vid`, `--pid`, optional `--interface`, and `--erase`. The secret is entered
interactively with echo disabled; it is not passed as a command-line argument. A successful upload prints `OK` after
receiving an acknowledgment.

By default, device discovery uses Raw HID Usage Page `0xFF60` and Usage `0x61`. If `--interface` is supplied, the USB
interface number is used instead. The uploader requires exactly one matching interface.

### Linux

With the `libusb` backend of HIDAPI, the enumerated usage page and usage may both be zero. In that case select the Raw
HID interface explicitly. Interface 1 has been verified on the K1 Version 6.

Grant your user access to the keyboard, so that the uploader does not have to run as root. Create
`/etc/udev/rules.d/70-qmk-secrets.rules`, with the VID and PID of your keyboard (lowercase hex):

```udev
SUBSYSTEM=="usb", ENV{DEVTYPE}=="usb_device", ATTR{idVendor}=="3434", ATTR{idProduct}=="0d10", TAG+="uaccess"
SUBSYSTEM=="usb", ENV{DEVTYPE}=="usb_device", ATTR{idVendor}=="3434", ATTR{idProduct}=="0210", TAG+="uaccess"
```

Reload the rules:

```sh
sudo udevadm control --reload-rules
```

Disconnect and reconnect the keyboard so the new rules are applied. Reloading the rules alone does not update
permissions for an already connected device. The `uaccess` tag grants access to the active local session through
systemd-logind.

Running the uploader as root (`sudo python3 upload.py ...`) works as well, and was tested, but it is not recommended.
Set up the udev rule and run the tool as an ordinary user.

Upload a secret to slot 1 on the K1 Version 6:

```sh
python3 upload.py --slot 1 --vid 0x3434 --pid 0x0D10 --interface 1
```

Erase slot 1:

```sh
python3 upload.py --slot 1 --vid 0x3434 --pid 0x0D10 --interface 1 --erase
```

For the K1 Pro, use PID `0x0210`. Verify its Raw HID interface number before supplying `--interface`.

To inspect the USB interfaces:

```sh
sudo lsusb -v -d 3434:0d10
```

If `open failed` is reported, check USB device permissions. Running the uploader once as root can help
distinguish a permissions issue from a transport or firmware issue; do not keep using root. If enumeration fails with zero matching interfaces, check VID/PID
and the interface selector. An `ACK timeout` means the uploader did not receive an acknowledgment within three seconds;
it does not establish whether the EEPROM was modified.

The K1 Version 6 upload, playback and unprivileged Linux access after a keyboard restart have been verified.

### Windows

Pending verification.

## Public API

```c
bool secrets_store(uint8_t slot, const char *value, size_t length);
bool secrets_play(uint8_t slot);
bool secrets_erase(uint8_t slot);
bool secrets_erase_all(void);
bool secrets_is_present(uint8_t slot);
bool secrets_is_keycode(uint16_t keycode);
bool secrets_raw_hid_receive(uint8_t *data, uint8_t length);
```

The C API and wire protocol use zero-based slot indices (0–3). The CLI and keycode aliases use one-based slot numbers
(1–4).

`secrets_store()` replaces the selected slot. A zero-length value clears it. `secrets_erase_all()` clears every slot
synchronously and returns the result of the operation. `secrets_is_keycode()` tells whether a keycode belongs to this
module. There is no API returning the stored string. The Raw HID handler can be used as part of a shared dispatcher: it
returns `true` for reports addressed to this module and zeroes such a report in place, so the secret does not stay in
the receive buffer.

## Raw HID protocol

Each report contains 32 bytes. HIDAPI requires a leading zero report ID when writing; this extra byte is not part of the
firmware payload.

| Byte offset | Upload                | Acknowledgment   |
|-------------|-----------------------|------------------|
| 0–3         | `SEC1`                | `ACK1`           |
| 4           | Slot index (0–3)      | Slot index (0–3) |
| 5           | Payload length (0–16) | Zero             |
| 6–21        | Payload               | Zero             |
| 22–31       | Reserved (ignored)    | Zero             |

A zero-length upload clears the specified slot. Incorrect report sizes, magic values, slot indices and payload lengths
are silently rejected. A failed storage operation also produces no ACK. A successful ACK confirms logical EEPROM
read-back equality, not physical flash durability or validity for playback.

No commands are provided for reading stored secrets or triggering playback over Raw HID.

## Storage and validation

Each EEPROM slot contains a one-byte length followed by 16 payload bytes. Character content is not checked by the
firmware on upload. Before playback, the module verifies the stored length and every byte of the declared payload. Only
`0x20` through `0x7E` inclusive are accepted. Invalid content (including an embedded NUL) silently discards the entire
playback operation. The uploader itself accepts ASCII input and enforces the maximum length.

Playback temporarily clears active modifiers. An active Caps Lock would invert the letter case of the secret, so
playback turns it off first and does not turn it back on. QMK Send String still depends on the host keyboard layout and
dead-key behavior.

## Security model

Secrets are stored in plaintext. Uploads require no physical authorization; a host with Raw HID access can overwrite or
erase slots. No secret contents are returned through this protocol. Ordinary keyboard reports expose the string to the
host during playback.

The module has no keyboard lock of its own, so physical access equals access to every stored secret. Recommendations:

- Store only secrets whose disclosure you can live with, and keep a second factor on anything that matters.
- Bind the playback keys on a layer, not on the base layer, so that a stray key press does not type a password into a
  chat window.
- Keep `SECRETS_ERASE_ALL` within reach and use it before the keyboard leaves your hands.
- Add a keyboard lock that requires a key sequence before playback. Such a lock must gate the module's playback path
  (for example by returning `false` from `process_record_secrets_kb()` while locked), rather than relying solely on
  `process_record_user()`, which runs after Community Module hooks.
- Keep `debug_keyboard` off on a keyboard with the console enabled: QMK then prints every keyboard report, including a
  secret being typed, to the console.

Emergency erase clears logical EEPROM immediately, but it is not a forensic wipe of wear-levelled flash. EEPROM writes
are synchronous but are not guaranteed atomic across power loss. Changes to the QMK module storage layout may require
re-uploading secrets.
