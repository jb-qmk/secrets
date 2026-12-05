#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bool secrets_store(uint8_t slot, const char *value, size_t length);
bool secrets_play(uint8_t slot);
bool secrets_erase(uint8_t slot);
bool secrets_erase_all(void);
bool secrets_is_present(uint8_t slot);
bool secrets_is_keycode(uint16_t keycode);
bool secrets_raw_hid_receive(uint8_t *data, uint8_t length);

// ---- Password guard ----------------------------------------------------------------------------
// Slot 1 (index 0) is the password. Once locked, a play key asks for it before playing.

typedef enum {
    SECRETS_GUARD_LOCKED, // the lock took effect
    SECRETS_GUARD_START,  // a play key was pressed while protected, password entry begins
    SECRETS_GUARD_KEY,    // a key press was taken by the password entry
    SECRETS_GUARD_MATCH,  // the password matched, the requested slot is being played
    SECRETS_GUARD_CANCEL, // Esc, Enter, timeout, erase or reset: nothing is played
} secrets_guard_event_t;

// Turns protection on and stores it in EEPROM. Fails while slot 1 is empty: there is no password.
bool secrets_lock(void);

// Protection is on and there is a password.
bool secrets_is_protected(void);

// A password is being entered.
bool secrets_guard_is_active(void);

// Abandons a password entry in progress. Protection itself is kept.
void secrets_reset(void);

// Feedback hook, e.g. for an LED. Called for every event.
void secrets_guard_event_user(secrets_guard_event_t event);
