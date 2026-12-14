// Store Mnemonic Page — encrypt and save to flash or SD card

#include "store_mnemonic.h"
#include "../core/key.h"
#include "../core/storage.h"
#include "../qr/seedqr.h"
#include "../ui/dialog.h"
#include "../ui/input_helpers.h"
#include "../ui/oneshot.h"
#include "../ui/theme_widgets.h"
#include "../utils/secure_mem.h"
#include "../utils/session_cleanup.h"
#include "shared/kef_encrypt_page.h"

#include <lvgl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wally_core.h>

static lv_obj_t *main_screen = NULL;
static lv_obj_t *progress_dialog = NULL;
static ui_oneshot_t save_timer;
static void (*return_callback)(void) = NULL;
static storage_location_t target_location;

/* Data to encrypt (compact SeedQR binary entropy) */
static unsigned char *compact_seedqr_data = NULL;
static size_t compact_seedqr_len = 0;

/* Pending save (valid between encrypt success and deferred save) */
static const uint8_t *pending_envelope = NULL;
static size_t pending_envelope_len = 0;
static const char *pending_id = NULL;

/* Label step (mirrors the SeedKeeper backup flow): the user may
 * type a file label, or leave it empty to use the seed fingerprint
 * (8 hex chars) as the backup ID. */
static ui_text_input_t label_input = {0};
static lv_obj_t *label_hint = NULL;
static lv_obj_t *s_parent = NULL;
static char fingerprint_label[9] = "";
static char chosen_label[64] = "";

/* ---------- Navigation ---------- */

static void go_back(void) {
  if (return_callback)
    return_callback();
}

/* ---------- Save result handling ---------- */

static void save_success_dialog_cb(void *user_data) {
  (void)user_data;
  go_back();
}

static void do_save(void) {
  char saved_id[64] = {0};
  if (pending_id)
    snprintf(saved_id, sizeof(saved_id), "%s", pending_id);

  esp_err_t ret = storage_save_mnemonic(target_location, pending_id,
                                        pending_envelope, pending_envelope_len);

  pending_envelope = NULL;
  pending_envelope_len = 0;
  pending_id = NULL;

  ui_delete_obj(&progress_dialog);
  kef_encrypt_page_destroy();

  if (ret == ESP_OK) {
    const char *loc_name =
        (target_location == STORAGE_FLASH) ? "flash" : "SD card";
    char msg[128];
    snprintf(msg, sizeof(msg), "Mnemonic saved to %s as: %s", loc_name,
             saved_id);
    dialog_show_info("Saved", msg, save_success_dialog_cb, NULL,
                     DIALOG_STYLE_OVERLAY);
  } else {
    dialog_show_error_timeout("Failed to save", go_back, 0);
  }
}

static void overwrite_confirm_cb(bool confirmed, void *user_data) {
  (void)user_data;
  if (confirmed) {
    do_save();
  } else {
    pending_envelope = NULL;
    pending_envelope_len = 0;
    pending_id = NULL;
    ui_delete_obj(&progress_dialog);
    kef_encrypt_page_destroy();
    go_back();
  }
}

static void deferred_save_cb(lv_timer_t *timer) {
  (void)timer;

  if (storage_mnemonic_exists(target_location, pending_id)) {
    ui_delete_obj(&progress_dialog);
    dialog_show_danger_confirm(
        "A backup with this ID already exists. Overwrite?",
        overwrite_confirm_cb, NULL, DIALOG_STYLE_OVERLAY);
    return;
  }

  do_save();
}

/* ---------- Encrypt callbacks ---------- */

static void encrypt_return_cb(void) {
  kef_encrypt_page_destroy();
  go_back();
}

static void encrypt_success_cb(const char *id, const uint8_t *envelope,
                               size_t len) {
  /* Envelope and ID remain valid until kef_encrypt_page_destroy() */
  pending_envelope = envelope;
  pending_envelope_len = len;
  pending_id = id;

  /* Show "Saving..." and defer the actual save so LVGL can render
     before the potentially-blocking storage call */
  progress_dialog =
      dialog_show_progress("KEF", "Saving...", DIALOG_STYLE_OVERLAY);
  ui_oneshot_start(&save_timer, deferred_save_cb, 50);
}

/* ---------- Label step ---------- */

static void label_ready_cb(lv_event_t *e) {
  const char *text = lv_textarea_get_text(label_input.textarea);
  snprintf(chosen_label, sizeof(chosen_label), "%s", text ? text : "");
  if (!chosen_label[0])
    snprintf(chosen_label, sizeof(chosen_label), "%s", fingerprint_label);
  ui_secure_clear_textarea(label_input.textarea);
  ui_text_input_hide(&label_input);
  if (label_hint)
    lv_obj_add_flag(label_hint, LV_OBJ_FLAG_HIDDEN);
  kef_encrypt_page_create(s_parent, encrypt_return_cb, encrypt_success_cb,
                          compact_seedqr_data, compact_seedqr_len, chosen_label,
                          true);
}

static void label_back_cb(lv_event_t *e) {
  (void)e;
  go_back();
}

/* ---------- Page lifecycle ---------- */

void store_mnemonic_page_create(lv_obj_t *parent, void (*return_cb)(void),
                                storage_location_t location) {
  session_cleanup_register(store_mnemonic_page_destroy);
  if (!parent || !key_is_loaded())
    return;

  return_callback = return_cb;
  s_parent = parent;
  target_location = location;

  /* Get mnemonic and convert to compact SeedQR (binary entropy) */
  char *mnemonic = NULL;
  if (!key_get_mnemonic(&mnemonic) || !mnemonic) {
    dialog_show_error_timeout("Failed to get mnemonic", return_cb, 0);
    return;
  }

  compact_seedqr_data =
      mnemonic_to_compact_seedqr(mnemonic, &compact_seedqr_len);

  /* Securely free mnemonic immediately */
  SECURE_FREE_STRING(mnemonic);

  if (!compact_seedqr_data) {
    dialog_show_error_timeout("Failed to prepare data", return_cb, 0);
    return;
  }

  /* Create background screen */
  const char *title =
      (location == STORAGE_FLASH) ? "Save to Flash" : "Save to SD Card";
  main_screen = theme_create_page_container(parent);
  lv_obj_t *title_label = lv_label_create(main_screen);
  lv_label_set_text(title_label, title);
  lv_obj_set_style_text_font(title_label, theme_font_medium(), 0);
  lv_obj_set_style_text_color(title_label, primary_color(), 0);
  lv_obj_align(title_label, LV_ALIGN_CENTER, 0, 0);

  /* Label step first (SeedKeeper-backup pattern): free-text label,
   * empty falls back to the seed fingerprint as the backup ID. */
  {
    uint8_t fp[4];
    if (key_get_fingerprint(fp)) {
      static const char hexd[] = "0123456789abcdef";
      for (size_t i = 0; i < sizeof(fp); i++) {
        fingerprint_label[2 * i] = hexd[fp[i] >> 4];
        fingerprint_label[2 * i + 1] = hexd[fp[i] & 0xF];
      }
      fingerprint_label[2 * sizeof(fp)] = '\0';
    }
  }
  ui_create_back_button(main_screen, label_back_cb);
  ui_text_input_create(&label_input, main_screen, "Label", false,
                       label_ready_cb);
  ui_text_input_show(&label_input);
  if (!label_hint && label_input.textarea) {
    char hint[64];
    label_hint = lv_label_create(main_screen);
    lv_label_set_long_mode(label_hint, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(label_hint, LV_PCT(85));
    lv_obj_align_to(label_hint, label_input.textarea, LV_ALIGN_OUT_BOTTOM_MID,
                    0, 10);
    theme_apply_label(label_hint, false);
    lv_obj_set_style_text_font(label_hint, theme_font_medium(), 0);
    snprintf(hint, sizeof(hint), "Leave empty to use the seed fingerprint %s.",
             fingerprint_label);
    lv_label_set_text(label_hint, hint);
  }
}

void store_mnemonic_page_show(void) { ui_show(main_screen); }

void store_mnemonic_page_hide(void) { ui_hide(main_screen); }

void store_mnemonic_page_destroy(void) {
  session_cleanup_unregister(store_mnemonic_page_destroy);
  if (label_input.textarea)
    ui_text_input_destroy(&label_input);
  label_hint = NULL; /* child of main_screen, deleted with it */
  ui_oneshot_cancel(&save_timer);
  ui_delete_obj(&progress_dialog);

  kef_encrypt_page_destroy();

  pending_envelope = NULL;
  pending_envelope_len = 0;
  pending_id = NULL;

  SECURE_FREE_BUFFER(compact_seedqr_data, compact_seedqr_len);
  compact_seedqr_len = 0;

  ui_delete_obj(&main_screen);

  return_callback = NULL;
}
