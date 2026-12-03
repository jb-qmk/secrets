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
