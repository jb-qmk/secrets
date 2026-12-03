#include "quantum.h"
#include "raw_hid.h"
#include "send_string.h"
#include "secrets.h"
#include <string.h>

ASSERT_COMMUNITY_MODULES_MIN_API_VERSION(1, 1, 3);

#define SECRETS_REPORT_SIZE 32
#define SECRETS_PAYLOAD_OFFSET 6

typedef struct {
    uint8_t length;
    uint8_t data[SECRETS_MAX_LENGTH];
} secret_slot_t;

_Static_assert(sizeof(secret_slot_t) * SECRETS_SLOT_COUNT == EECONFIG_MODULE_SECRETS_DATA_SIZE, "Invalid secrets storage size");
// A secret travels in a single 32-byte Raw HID report, after the 6-byte header: at most 26 bytes.
_Static_assert(SECRETS_MAX_LENGTH >= 1 && SECRETS_MAX_LENGTH <= SECRETS_REPORT_SIZE - SECRETS_PAYLOAD_OFFSET,
               "SECRETS_MAX_LENGTH must fit a single Raw HID report (1..26)");

static void wipe(void *data, size_t length) {
    volatile uint8_t *p = data;
    while (length--) {
        *p++ = 0;
    }
}

static uint32_t slot_offset(uint8_t slot) {
    return (uint32_t)slot * sizeof(secret_slot_t);
}

static bool read_slot(uint8_t slot, secret_slot_t *value) {
    return slot < SECRETS_SLOT_COUNT &&
           eeconfig_read_secrets_datablock(value, slot_offset(slot), sizeof(*value)) == sizeof(*value);
}

static bool write_slot(uint8_t slot, const secret_slot_t *value) {
    secret_slot_t check = {0};
    const bool success =
        eeconfig_update_secrets_datablock(value, slot_offset(slot), sizeof(*value)) == sizeof(*value) &&
        read_slot(slot, &check) && memcmp(value, &check, sizeof(check)) == 0;
    wipe(&check, sizeof(check));
    return success;
}

bool secrets_store(uint8_t slot, const char *value, size_t length) {
    if (slot >= SECRETS_SLOT_COUNT || length > SECRETS_MAX_LENGTH || (length && !value)) {
        return false;
    }

    secret_slot_t entry = {0};
    entry.length = (uint8_t)length;
    if (length) {
        memcpy(entry.data, value, length);
    }

    const bool success = write_slot(slot, &entry);
    wipe(&entry, sizeof(entry));
    return success;
}

bool secrets_erase(uint8_t slot) {
    return secrets_store(slot, NULL, 0);
}

bool secrets_erase_all(void) {
    bool success = true;
    for (uint8_t slot = 0; slot < SECRETS_SLOT_COUNT; ++slot) {
        if (!secrets_erase(slot)) {
            success = false;
        }
    }
    return success;
}

bool secrets_is_present(uint8_t slot) {
    secret_slot_t entry = {0};
    const bool present = read_slot(slot, &entry) && entry.length > 0 && entry.length <= SECRETS_MAX_LENGTH;
    wipe(&entry, sizeof(entry));
    return present;
}

static bool is_playable(const secret_slot_t *entry) {
    if (entry->length == 0 || entry->length > SECRETS_MAX_LENGTH) {
        return false;
    }
    for (uint8_t i = 0; i < entry->length; ++i) {
        if (entry->data[i] < 0x20 || entry->data[i] > 0x7E) {
            return false;
        }
    }
    return true;
}

bool secrets_play(uint8_t slot) {
    secret_slot_t entry = {0};
    if (!read_slot(slot, &entry) || !is_playable(&entry)) {
        wipe(&entry, sizeof(entry));
        return false;
    }

    char text[SECRETS_MAX_LENGTH + 1] = {0};
    memcpy(text, entry.data, entry.length);
    wipe(&entry, sizeof(entry));

    const uint8_t mods = get_mods();
    const uint8_t weak_mods = get_weak_mods();
#ifndef NO_ACTION_ONESHOT
    const uint8_t oneshot_mods = get_oneshot_mods();
    clear_oneshot_mods();
#endif
    clear_mods();
    clear_weak_mods();
    send_keyboard_report();

    // An active Caps Lock would invert the letter case of the secret. Turn it off; it is not restored.
    if (host_keyboard_led_state().caps_lock) {
        tap_code(KC_CAPS);
    }

    send_string(text);
    wipe(text, sizeof(text));

    set_mods(mods);
    set_weak_mods(weak_mods);
    send_keyboard_report();
#ifndef NO_ACTION_ONESHOT
    set_oneshot_mods(oneshot_mods);
#endif
    return true;
}

bool secrets_raw_hid_receive(uint8_t *data, uint8_t length) {
    if (!data || length < 4 || memcmp(data, "SEC1", 4) != 0) {
        return false;
    }

    // The report is consumed here: wipe it on every path, so the secret does not linger in the caller's buffer.
    const uint8_t slot   = length == SECRETS_REPORT_SIZE ? data[4] : 0;
    const uint8_t size   = length == SECRETS_REPORT_SIZE ? data[5] : 0;
    const bool    stored = length == SECRETS_REPORT_SIZE &&
                           secrets_store(slot, (const char *)(data + SECRETS_PAYLOAD_OFFSET), size);
    wipe(data, length);
    if (!stored) {
        return true;
    }

    uint8_t reply[SECRETS_REPORT_SIZE] = {'A', 'C', 'K', '1', slot};
    raw_hid_send(reply, sizeof(reply));
    return true;
}

// Explicit mapping: no assumption about the order or adjacency of the generated keycodes.
// One case per slot: adding or removing a slot means updating this switch and qmk_module.json.
_Static_assert(SECRETS_SLOT_COUNT == 4, "SECRETS_SLOT_COUNT must match the SECRETS_PLAY_* keycodes");
static bool keycode_to_slot(uint16_t keycode, uint8_t *slot) {
    switch (keycode) {
        case SECRETS_PLAY_1: *slot = 0; return true;
        case SECRETS_PLAY_2: *slot = 1; return true;
        case SECRETS_PLAY_3: *slot = 2; return true;
        case SECRETS_PLAY_4: *slot = 3; return true;
        default:             return false;
    }
}

bool secrets_is_keycode(uint16_t keycode) {
    uint8_t slot;
    return keycode == SECRETS_ERASE_ALL || keycode_to_slot(keycode, &slot);
}

bool process_record_secrets(uint16_t keycode, keyrecord_t *record) {
    if (!process_record_secrets_kb(keycode, record)) {
        return false;
    }

    uint8_t slot;
    if (keycode_to_slot(keycode, &slot)) {
        if (record->event.pressed) {
            secrets_play(slot);
        }
        return false;
    }

    if (keycode == SECRETS_ERASE_ALL) {
        if (record->event.pressed) {
            secrets_erase_all();
        }
        return false;
    }

    return true;
}
