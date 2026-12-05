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

// The password guard: slot 1 is the password, one byte after the slots says whether it is required.
#define GUARD_SLOT 0
#define GUARD_FLAG_OFFSET (SECRETS_SLOT_COUNT * sizeof(secret_slot_t))
#define GUARD_FLAG_PROTECTED 0x01
#define GUARD_IDLE 0xFF

_Static_assert(sizeof(secret_slot_t) * SECRETS_SLOT_COUNT + 1 == EECONFIG_MODULE_SECRETS_DATA_SIZE, "Invalid secrets storage size");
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

static bool read_guard_flag(void) {
    uint8_t flag = 0;
    return eeconfig_read_secrets_datablock(&flag, GUARD_FLAG_OFFSET, sizeof(flag)) == sizeof(flag) &&
           flag == GUARD_FLAG_PROTECTED;
}

static bool write_guard_flag(bool protected) {
    const uint8_t flag  = protected ? GUARD_FLAG_PROTECTED : 0;
    uint8_t       check = (uint8_t)~flag;
    return eeconfig_update_secrets_datablock(&flag, GUARD_FLAG_OFFSET, sizeof(flag)) == sizeof(flag) &&
           eeconfig_read_secrets_datablock(&check, GUARD_FLAG_OFFSET, sizeof(check)) == sizeof(check) && check == flag;
}

static bool store_slot(uint8_t slot, const char *value, size_t length) {
    secret_slot_t entry = {0};
    entry.length = (uint8_t)length;
    if (length) {
        memcpy(entry.data, value, length);
    }

    const bool success = write_slot(slot, &entry);
    wipe(&entry, sizeof(entry));
    return success;
}

// While protected, nothing is stored or erased: the only way out is secrets_erase_all().
bool secrets_store(uint8_t slot, const char *value, size_t length) {
    if (slot >= SECRETS_SLOT_COUNT || length > SECRETS_MAX_LENGTH || (length && !value) || secrets_is_protected()) {
        return false;
    }
    return store_slot(slot, value, length);
}

bool secrets_erase(uint8_t slot) {
    return secrets_store(slot, NULL, 0);
}

bool secrets_erase_all(void) {
    // Every slot is attempted, even after a failure. Protection is dropped only once every slot is gone.
    bool success = true;
    for (uint8_t slot = 0; slot < SECRETS_SLOT_COUNT; ++slot) {
        if (!store_slot(slot, NULL, 0)) {
            success = false;
        }
    }
    secrets_reset();
    return success && write_guard_flag(false);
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
    const bool    stored = length == SECRETS_REPORT_SIZE && secrets_store(slot, (const char *)(data + SECRETS_PAYLOAD_OFFSET), size);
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
    return keycode == SECRETS_ERASE_ALL || keycode == SECRETS_LOCK || keycode_to_slot(keycode, &slot);
}

// ---- Password guard ----------------------------------------------------------------------------
// While protected, a play key starts password entry. Every key press is taken (nothing reaches the
// host), converted to the character send_string() would type for it, and appended to a ring buffer.
// After every character the end of the buffer is compared with slot 1: a match plays the requested
// slot, so a typo needs no editing, just type the password again. Esc, Enter and the timeout give up.

static uint8_t      guard_slot = GUARD_IDLE;
static char         guard_buffer[SECRETS_MAX_LENGTH];
static uint8_t      guard_head;  // next write position
static uint8_t      guard_count; // characters in the buffer
static uint32_t     guard_time;  // last key press
static matrix_row_t guard_taken[MATRIX_ROWS]; // keys whose press was taken, so is their release

__attribute__((weak)) void secrets_guard_event_user(secrets_guard_event_t event) {}

static void guard_clear(void) {
    wipe(guard_buffer, sizeof(guard_buffer));
    guard_head  = 0;
    guard_count = 0;
}

static void guard_start(uint8_t slot) {
    guard_clear();
    guard_slot = slot;
    guard_time = timer_read32();
    secrets_guard_event_user(SECRETS_GUARD_START);
}

static void guard_end(secrets_guard_event_t event) {
    guard_clear();
    guard_slot = GUARD_IDLE;
    secrets_guard_event_user(event);
}

bool secrets_guard_is_active(void) {
    return guard_slot != GUARD_IDLE;
}

bool secrets_is_protected(void) {
    return read_guard_flag() && secrets_is_present(GUARD_SLOT);
}

bool secrets_lock(void) {
    if (!secrets_is_present(GUARD_SLOT) || !write_guard_flag(true)) {
        return false;
    }
    secrets_guard_event_user(SECRETS_GUARD_LOCKED);
    return true;
}

void secrets_reset(void) {
    if (secrets_guard_is_active()) {
        guard_end(SECRETS_GUARD_CANCEL);
    }
}

// Keys that keep working during password entry: modifiers (Shift is part of the password) and plain
// layer keys (the play keys may sit on a layer). Tap-hold keys are taken: their tap would type.
static bool guard_passes(uint16_t keycode) {
    return IS_MODIFIER_KEYCODE(keycode) || IS_QK_MOMENTARY(keycode) || IS_QK_LAYER_MOD(keycode) || IS_QK_TO(keycode) ||
           IS_QK_TOGGLE_LAYER(keycode) || IS_QK_ONE_SHOT_LAYER(keycode) || IS_QK_ONE_SHOT_MOD(keycode) ||
           secrets_is_keycode(keycode);
}

#define LUT_BIT(lut, c) ((pgm_read_byte(&(lut)[(c) / 8]) >> ((c) % 8)) & 0x01)

// The printable character send_string() types with this key and the current modifiers, 0 if none.
static char keypress_to_ascii(uint16_t keycode) {
    uint8_t mods = get_mods();
#ifndef NO_ACTION_ONESHOT
    mods |= get_oneshot_mods();
#endif
    if (IS_QK_MODS(keycode)) {
        const uint8_t key_mods = QK_MODS_GET_MODS(keycode);
        mods |= (key_mods & 0x10) ? (uint8_t)((key_mods & 0x0F) << 4) : (key_mods & 0x0F);
        keycode = QK_MODS_GET_BASIC_KEYCODE(keycode);
    }
    if (keycode > 0xFF || (mods & (MOD_MASK_CTRL | MOD_MASK_GUI | MOD_BIT(KC_LEFT_ALT)))) {
        return 0;
    }

    const bool shift = (mods & MOD_MASK_SHIFT) != 0;
    const bool altgr = (mods & MOD_BIT(KC_RIGHT_ALT)) != 0;
    for (uint8_t c = 0x20; c <= 0x7E; ++c) {
        if (pgm_read_byte(&ascii_to_keycode_lut[c]) == keycode && LUT_BIT(ascii_to_shift_lut, c) == shift &&
            LUT_BIT(ascii_to_altgr_lut, c) == altgr) {
            return (char)c;
        }
    }
    return 0;
}

static bool guard_matches(void) {
    secret_slot_t password = {0};
    bool          match    = read_slot(GUARD_SLOT, &password) && is_playable(&password) && guard_count >= password.length;
    for (uint8_t i = 0; match && i < password.length; ++i) {
        const uint8_t pos = (guard_head + SECRETS_MAX_LENGTH - password.length + i) % SECRETS_MAX_LENGTH;
        match             = guard_buffer[pos] == (char)password.data[i];
    }
    wipe(&password, sizeof(password));
    return match;
}

static void guard_key(uint16_t keycode) {
    guard_time = timer_read32();

    if (keycode == KC_ESC || keycode == KC_ENTER || keycode == KC_KP_ENTER) {
        guard_end(SECRETS_GUARD_CANCEL);
        return;
    }

    secrets_guard_event_user(SECRETS_GUARD_KEY);

    const char c = keypress_to_ascii(keycode);
    if (!c) {
        return;
    }
    guard_buffer[guard_head] = c;
    guard_head               = (guard_head + 1) % SECRETS_MAX_LENGTH;
    if (guard_count < SECRETS_MAX_LENGTH) {
        ++guard_count;
    }

    if (guard_matches()) {
        const uint8_t slot = guard_slot;
        guard_end(SECRETS_GUARD_MATCH);
        secrets_play(slot);
    }
}

bool pre_process_record_secrets(uint16_t keycode, keyrecord_t *record) {
    if (!pre_process_record_secrets_kb(keycode, record)) {
        return false;
    }

    // Combos and encoders have no matrix position: their press is taken, their release passes.
    const keypos_t     key     = record->event.key;
    const bool         tracked = key.row < MATRIX_ROWS && key.col < MATRIX_COLS;
    const matrix_row_t bit     = tracked ? (matrix_row_t)1 << key.col : 0;

    if (!record->event.pressed) {
        if (tracked && (guard_taken[key.row] & bit)) {
            guard_taken[key.row] &= ~bit;
            return false;
        }
        return true;
    }

    if (!secrets_guard_is_active() || guard_passes(keycode)) {
        return true;
    }

    if (tracked) {
        guard_taken[key.row] |= bit;
    }
    guard_key(keycode);
    return false;
}

void housekeeping_task_secrets(void) {
    housekeeping_task_secrets_kb();

    if (secrets_guard_is_active() && timer_elapsed32(guard_time) > SECRETS_GUARD_TIMEOUT_MS) {
        guard_end(SECRETS_GUARD_CANCEL);
    }
}

// ---- Keycodes ----------------------------------------------------------------------------------

bool process_record_secrets(uint16_t keycode, keyrecord_t *record) {
    if (!process_record_secrets_kb(keycode, record)) {
        return false;
    }

    uint8_t slot;
    if (keycode_to_slot(keycode, &slot)) {
        if (record->event.pressed) {
            // A play key during password entry starts it again, for its own slot.
            if (secrets_is_protected()) {
                guard_start(slot);
            } else {
                secrets_play(slot);
            }
        }
        return false;
    }

    if (keycode == SECRETS_LOCK) {
        if (record->event.pressed) {
            secrets_lock();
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
