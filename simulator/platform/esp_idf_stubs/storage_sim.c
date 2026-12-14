/*
 * Build the production storage module unchanged, with simulator-only POSIX
 * file hooks applied before storage.c is parsed.
 */

#include "sim_storage_hooks.h"

#include "../../../main/core/storage.c"

/* storage.c's wipe path reopens the pin/settings NVS handles after
 * nvs_flash_erase().  The full simulator links the real modules; the
 * storage smoke binary does not, so provide weak no-op fallbacks. */
__attribute__((weak)) esp_err_t settings_init(void) { return ESP_OK; }
__attribute__((weak)) void settings_deinit(void) {}
__attribute__((weak)) esp_err_t pin_init(void) { return ESP_OK; }
__attribute__((weak)) void pin_deinit(void) {}
