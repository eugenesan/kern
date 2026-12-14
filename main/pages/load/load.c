// Load Page — flash file browser feeding scan_load_content()
//
// Upstream this browsed the SD card via sd_file_browser; Nexus 5 has
// no SD slot, so it lists internal flash storage instead
// (storage_browser over /spiffs, the same flat list Load-from-Flash
// uses for mnemonics).  File content is sniffed by scan_load_content.

#include "load.h"
#include "../../core/storage.h"
#include "../../ui/dialog.h"
#include "../../utils/secure_mem.h"
#include "../../utils/session_cleanup.h"
#include "../scan/scan.h"
#include "../shared/storage_browser.h"
#include "sd_card.h"
#include <dirent.h>
#include <lvgl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void (*load_return_cb)(void) = NULL;

/* ---------- Loaded-content flow callbacks ---------- */

// Invoked when the loaded-content flow errors out or is backed out of —
// return to the browser so another file can be picked.
static void load_finished_cb(void) {
  scan_page_destroy();
  storage_browser_show();
}

// Invoked when a signing flow runs to completion — nothing left to browse
// for, so return all the way to the caller (home).
static void load_complete_cb(void) {
  scan_page_destroy();
  if (load_return_cb)
    load_return_cb();
}

/* ---------- Flash listing (flat; content sniffed downstream) ---------- */

static esp_err_t load_list_files(storage_location_t loc, char ***out,
                                 int *count) {
  (void)loc;
  *out = NULL;
  *count = 0;

  /* Ensure the /spiffs bridge exists even when this browser is the
   * first storage operation of the session (storage_init registers
   * the mount and creates the symlink on target builds). */
  esp_err_t ret = storage_init();
  if (ret != ESP_OK)
    return ret;

  DIR *d = opendir(STORAGE_FLASH_BASE_PATH);
  if (!d)
    return ESP_FAIL;

  char **files = NULL;
  int n = 0;
  struct dirent *de;
  while ((de = readdir(d)) != NULL) {
    if (de->d_name[0] == '.')
      continue;
    char **tmp = realloc(files, (size_t)(n + 1) * sizeof(char *));
    if (!tmp) {
      storage_free_file_list(files, n);
      closedir(d);
      return ESP_ERR_NO_MEM;
    }
    files = tmp;
    files[n] = strdup(de->d_name);
    if (!files[n]) {
      storage_free_file_list(files, n);
      closedir(d);
      return ESP_ERR_NO_MEM;
    }
    n++;
  }
  closedir(d);
  *out = files;
  *count = n;
  return ESP_OK;
}

static esp_err_t load_delete_file(storage_location_t loc,
                                  const char *filename) {
  char path[512];
  (void)loc;
  snprintf(path, sizeof(path), "%s/%s", STORAGE_FLASH_BASE_PATH, filename);
  return unlink(path) == 0 ? ESP_OK : ESP_FAIL;
}

static char *load_get_display_name(storage_location_t loc,
                                   const char *filename) {
  (void)loc;
  return strdup(filename);
}

static void load_selected(int idx, const char *filename) {
  char path[512];
  (void)idx;

  snprintf(path, sizeof(path), "%s/%s", STORAGE_FLASH_BASE_PATH, filename);

  uint8_t *data = NULL;
  size_t len = 0;
  esp_err_t ret = sd_card_read_file(path, &data, &len);
  if (ret != ESP_OK || !data || len == 0) {
    free(data);
    dialog_show_error_timeout(ret == ESP_ERR_INVALID_SIZE
                                  ? "File is too large"
                                  : "Failed to read file",
                              NULL, 0);
    return;
  }

  storage_browser_hide();
  scan_load_content(lv_screen_active(), data, len, STORAGE_FLASH_BASE_PATH,
                    filename, load_finished_cb, load_complete_cb);
  SECURE_FREE_BUFFER(data, len); /* the file may hold a mnemonic */
}

/* ---------- Public lifecycle ---------- */

void load_page_create(lv_obj_t *parent, void (*return_cb)(void)) {
  session_cleanup_register(load_page_destroy);
  if (!parent)
    return;

  load_return_cb = return_cb;

  storage_browser_config_t config = {
      .item_type_name = "file",
      .location = STORAGE_FLASH,
      .list_files = load_list_files,
      .delete_file = load_delete_file,
      .get_display_name = load_get_display_name,
      .load_selected = load_selected,
      .return_cb = return_cb,
  };
  storage_browser_create(parent, &config);
}

void load_page_show(void) { storage_browser_show(); }

void load_page_hide(void) { storage_browser_hide(); }

void load_page_destroy(void) {
  session_cleanup_unregister(load_page_destroy);
  storage_browser_destroy();
  load_return_cb = NULL;
}
