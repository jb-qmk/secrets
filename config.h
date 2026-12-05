#pragma once

#define SECRETS_SLOT_COUNT 4
#define SECRETS_MAX_LENGTH 16

// Slots, then one byte: the password guard flag.
#define EECONFIG_MODULE_SECRETS_DATA_SIZE (SECRETS_SLOT_COUNT * (SECRETS_MAX_LENGTH + 1) + 1)
#define EECONFIG_MODULE_SECRETS_DATA_VERSION 2

// Password entry is abandoned after this time without a key press.
#ifndef SECRETS_GUARD_TIMEOUT_MS
#    define SECRETS_GUARD_TIMEOUT_MS 10000
#endif
