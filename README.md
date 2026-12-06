# Secrets

**Your frequently used strings, wherever your keyboard goes.**

A QMK Community Module for storing and replaying short strings directly from your keyboard.

Tired of hardcoding strings into your keymap and recompiling firmware whenever they change? With Secrets, you can update
them over USB, store them in the keyboard's EEPROM and recall them using dedicated keys.

The stored values travel with your keyboard. Once uploaded, they can be used on another computer without installing any
additional software.

Use it for short identifiers, frequently entered commands, access codes or other strings you would rather not type
repeatedly.

## Key features

- **Persistent storage** — four independent slots, each holding up to 26 bytes by default.
- **Runtime provisioning** — update stored strings over USB Raw HID without rebuilding or flashing firmware.
- **Standalone playback** — standard keyboard input through QMK Send String.
- **Optional password guard** — require a password entered directly on the keyboard before playback.
- **Persistent lock** — the guard survives power cycles and prevents remote modification of stored values.
- **Write-only provisioning protocol** — no Raw HID command for retrieving stored strings or triggering playback.
- **Emergency erase** — clear all slots with a dedicated key.
- **Custom feedback** — integrate password entry events with status LEDs, sound or other firmware features.
- **No VIA dependency** — a Python command-line upload tool is included.

## How it works

There are three independent activities:

- **Provisioning:** connect the keyboard over USB and upload strings using the supplied Python tool.
- **Storage:** the keyboard retains the strings in EEPROM, including across power cycles.
- **Playback:** press a dedicated key to type the selected string into the active application.

With the optional password guard enabled, playback requires entering the password stored in slot 1. Password characters
are processed by the keyboard rather than sent as text to the host. The requested string is typed once the password
matches.

## Important security considerations

**A keyboard is not a password manager.**

Secrets are stored in plaintext. The password guard controls keycode-based playback and prevents modification through
Raw HID, but it does not encrypt the stored data or protect against physical extraction.

Use this module for values whose disclosure you can tolerate. Do not store master passwords, banking credentials,
recovery codes or other high-value secrets.

Keep the emergency erase key accessible and use it before lending, selling or sending your keyboard for repair.
Emergency erase clears logical EEPROM storage; it is not a forensic wipe of the underlying flash.

See the [Security model](#security-model) section for details.

## Integration

Requires QMK Community Modules API 1.1.3 or later.

```bash
git submodule add https://github.com/jb-qmk/secrets.git modules/jbanaszczyk/secrets
```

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

| Keycode             | Alias     | Action                                                               |
|---------------------|-----------|----------------------------------------------------------------------|
| `SECRETS_PLAY_1`    | `SEC_1`   | Play slot 1                                                          |
| `SECRETS_PLAY_2`    | `SEC_2`   | Play slot 2                                                          |
| `SECRETS_PLAY_3`    | `SEC_3`   | Play slot 3                                                          |
| `SECRETS_PLAY_4`    | `SEC_4`   | Play slot 4                                                          |
| `SECRETS_ERASE_ALL` | `SEC_CLR` | Erase all slots immediately on key-down, turn the password guard off |
| `SECRETS_LOCK`      | `SEC_LCK` | Turn the password guard on (needs a password in slot 1)              |

Playback does not append Enter. Empty or invalid slots produce no keystrokes.

When using Dynamic Macros, exclude these keycodes from recording, so that a macro can never replay a secret or an erase:

```c
bool dynamic_macro_valid_key_user(uint16_t keycode, keyrecord_t *record) {
    return !secrets_is_keycode(keycode);
}
```

## Password guard

Slot 1 doubles as a password. `SECRETS_LOCK` turns the guard on, and the setting survives a power cycle. From then on a
play key does not type its secret right away:

1. Press a play key (`SEC_1` ~ `SEC_4`). The keyboard is now waiting for the password.
2. Type the password from slot 1. Every key press is taken by the module; nothing reaches the host, not even a key
   the password does not contain. Modifiers and plain layer keys keep working, so Shift and the layer key that holds the
   play keys behave as usual.
3. The requested slot is typed as soon as the last characters typed match the password. No Enter is needed. After a
   typo there is no need to correct anything: just type the whole password again.
4. Esc, Enter, or `SECRETS_GUARD_TIMEOUT_MS` without a key press give up. Nothing is typed.

A key press is turned into a character the same way Send String turns a character into a key press, so the password
is typed on the same layout that playback uses. The state of Caps Lock on the host does not matter.

While the guard is on, every upload and erase over Raw HID is rejected (no ACK). There is no key to turn the guard off:
only `SECRETS_ERASE_ALL` does it, together with erasing every slot. While slot 1 is empty the guard has no effect, and
`SECRETS_LOCK` does nothing.

The guard keeps a play key from typing a secret into a window that happens to have focus, and it stops a passer-by
who presses one. It does not protect the stored data: the secrets, the password included, are in plaintext in the
flash of the keyboard, which can be read through the bootloader.

Feedback is up to you. The module calls `secrets_guard_event_user()` on every step, for example to flash an LED on each
key press while the password is being entered. Call `secrets_reset()` to give up a password entry in progress, e.g. on
idle or wake-up. Without `SECRETS_LOCK` in the keymap the guard is never turned on.

### External locking

If you use an external lock, make sure that unplugging and reconnecting the keyboard does not unlock it.

### Usage examples

#### Direct playback

1. Just add `SEC_n` keys to your keymap

#### Password-guarded playback

1. Add `SEC_n` keys to your keymap
2. Add `SEC_CLR` and `SEC_LOCK` keys to your keymap up to your taste

#### Dedicated keyboard password

1. Add `SEC_2`..`SEC_4` keys to your keymap
2. Add `SEC_CLR` and `SEC_LCK` keys to your keymap
3. Treat slot 1 as just keyboard password, not exposed via `SEC_1` key

## Configuration

| Option                     | Default | Meaning                                                     |
|----------------------------|---------|-------------------------------------------------------------|
| `SECRETS_SLOT_COUNT`       | 4       | Number of slots, fixed (see below)                          |
| `SECRETS_MAX_LENGTH`       | 26      | Maximum secret length in bytes, 1 to 26                     |
| `SECRETS_GUARD_TIMEOUT_MS` | 10000   | Password entry gives up after this time without a key press |

`SECRETS_SLOT_COUNT` and `SECRETS_MAX_LENGTH` are set in the module's `config.h`. The slot count is tied to the four
`SECRETS_PLAY_*` keycodes and the build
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

You will find VID and PID in `info.json` and/or `keyboard.json`

The uploader accepts `--slot` (1–4), `--vid`, `--pid`, optional `--interface`, and `--erase`. The secret is entered
interactively with echo disabled; it is not passed as a command-line argument. A successful upload prints `OK` after
receiving an acknowledgment.

By default, device discovery uses Raw HID Usage Page `0xFF60` and Usage `0x61`. If `--interface` is supplied, the USB
interface number is used instead. The uploader requires exactly one matching interface.

### Predefined values

If you change `SECRETS_SLOT_COUNT` or `SECRETS_MAX_LENGTH` in `config.h` - update values in `upload.py`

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
distinguish a permissions issue from a transport or firmware issue; do not keep using root. If enumeration fails with
zero matching interfaces, check VID/PID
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

bool secrets_lock(void);
bool secrets_is_protected(void);
bool secrets_guard_is_active(void);
void secrets_reset(void);
void secrets_guard_event_user(secrets_guard_event_t event); // weak, implement it for feedback
```

The C API and wire protocol use zero-based slot indices (0–3). The CLI and keycode aliases use one-based slot numbers
(1–4).

`secrets_store()` replaces the selected slot. A zero-length value clears it. `secrets_erase_all()` clears every slot
synchronously and returns the result of the operation. `secrets_is_keycode()` tells whether a keycode belongs to this
module. There is no API returning the stored string. The Raw HID handler can be used as part of a shared dispatcher: it
returns `true` for reports addressed to this module and zeroes such a report in place, so the secret does not stay in
the receive buffer.

`secrets_play()` does not ask for the password: the guard sits in front of the keycodes, not of the C API.
`secrets_store()` and `secrets_erase()` return `false` while the guard is on. `secrets_lock()` returns
`false` while slot 1 is empty. `secrets_is_protected()` is true when the guard is on and there is a password.
`secrets_guard_event_user()` receives `SECRETS_GUARD_LOCKED`, `SECRETS_GUARD_START`, `SECRETS_GUARD_KEY`,
`SECRETS_GUARD_MATCH` or `SECRETS_GUARD_CANCEL`.

## Raw HID protocol

Each report contains 32 bytes. HIDAPI requires a leading zero report ID when writing; this extra byte is not part of the
firmware payload.

| Byte offset | Upload                | Acknowledgment   |
|-------------|-----------------------|------------------|
| 0–3         | `SEC1`                | `ACK1`           |
| 4           | Slot index (0–3)      | Slot index (0–3) |
| 5           | Payload length (0–26) | Zero             |
| 6–31        | Payload               | Zero             |

A zero-length upload clears the specified slot. Incorrect report sizes, magic values, slot indices and payload lengths
are silently rejected, and so is every upload while the password guard is on. A failed storage operation also produces
no ACK. A successful ACK confirms logical EEPROM
read-back equality, not physical flash durability or validity for playback.

No commands are provided for reading stored secrets or triggering playback over Raw HID.

## Storage and validation

Each EEPROM slot contains a one-byte length followed by 26 payload bytes. One byte after the slots holds the
password guard setting. Adding it changed the storage layout (data version 2): secrets uploaded before have to be
uploaded again. Character content is not checked by the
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

Without the password guard, physical access equals access to every stored secret. With it, a key press alone reveals
nothing, but the flash can still be read. Recommendations:

- Store only secrets whose disclosure you can live with, and keep a second factor on anything that matters.
- Bind the playback keys on a layer, not on the base layer, so that a stray key press does not type a password into a
  chat window.
- Keep `SECRETS_ERASE_ALL` within reach and use it before the keyboard leaves your hands.
- Turn the password guard on. A lock of your own must gate the module's playback path (for example by returning
  `false` from `process_record_secrets_kb()` while locked), rather than relying solely on `process_record_user()`,
  which runs after Community Module hooks.
- Keep `debug_keyboard` off on a keyboard with the console enabled: QMK then prints every keyboard report, including a
  secret being typed, to the console.

Emergency erase clears logical EEPROM immediately, but it is not a forensic wipe of wear-levelled flash. EEPROM writes
are synchronous but are not guaranteed atomic across power loss. Changes to the QMK module storage layout may require
re-uploading secrets.
