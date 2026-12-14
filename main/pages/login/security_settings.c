// Security Settings Page - PIN management, session timeout and secure boot

#include "security_settings.h"
#include "../../core/key.h"
#include "../../core/pin.h"
#include "../../core/settings.h"
#include "../../ui/dialog.h"
#include "../../ui/dropdown_page.h"
#include "../../ui/menu.h"
#include "../../ui/session.h"
#include "../../ui/theme_widgets.h"
#include "../../utils/session_cleanup.h"
#include "../pin/pin_page.h"
#include "../pin/pin_settings.h"
#include "../session_lock.h"
#include "../shared/wipe_flash_dialog.h"
#include "device_verify_page.h"
#include "secure_boot_page.h"
#ifdef KERN_BARE_INIT
#include "bare_init.h"
#endif
#include <lvgl.h>
#include <stdio.h>

// -- Top-level security menu --
static ui_menu_t *security_menu = NULL;
static lv_obj_t *security_screen = NULL;
static void (*return_callback)(void) = NULL;

// -- Session timeout detail page --
static lv_obj_t *timeout_screen = NULL;

static void rebuild_menu(void);
static void destroy_timeout_page(void);

// ── PIN setup/settings ──

static void pin_setup_complete(void) {
  pin_page_destroy();
  rebuild_menu();
  ui_menu_show(security_menu);
}

static void pin_setup_cancel(void) {
  pin_page_destroy();
  ui_menu_show(security_menu);
}

static void setup_pin_cb(void) {
  ui_menu_hide(security_menu);
  pin_page_create(lv_screen_active(), PIN_PAGE_SETUP, pin_setup_complete,
                  pin_setup_cancel);
}

static void pin_settings_return(void) {
  pin_settings_page_destroy();
  rebuild_menu();
  ui_menu_show(security_menu);
}

static void pin_settings_verified(void) {
  pin_page_destroy();
  pin_settings_page_create(lv_screen_active(), pin_settings_return);
  pin_settings_page_show();
}

static void pin_settings_cancel(void) {
  pin_page_destroy();
  ui_menu_show(security_menu);
}

static void pin_settings_cb(void) {
  ui_menu_hide(security_menu);
  pin_page_create(lv_screen_active(), PIN_PAGE_UNLOCK, pin_settings_verified,
                  pin_settings_cancel);
}

// ── Session timeout detail page ──

// Timeout options: index → seconds (0=off)
static const uint16_t timeout_values[] = {0,   120, 180, 240, 300,
                                          360, 420, 480, 540, 600};
static const char *timeout_labels[] = {"Off",   "2 min", "3 min", "4 min",
                                       "5 min", "6 min", "7 min", "8 min",
                                       "9 min", "10 min"};
/* Options actually offered (filtered list + index map), rebuilt per
 * page open: with both timers enabled the session timeout must stay
 * at least 1 min above the screensaver, so violating values are not
 * listed at all (select-then-snap-back was confusing).  The current
 * persisted value is always included, even if a legacy combination
 * violates the rule, so the page shows what is stored. */
static uint16_t timeout_dyn_values[10];
static int timeout_dyn_count = 0;

static uint16_t build_timeout_options(uint16_t saver, uint16_t cur, char *buf,
                                      size_t buf_size) {
  timeout_dyn_count = 0;
  size_t off = 0;
  uint16_t sel = 0;
  bool found = false;
  if (buf_size)
    buf[0] = '\0';
  for (size_t i = 0; i < sizeof(timeout_values) / sizeof(timeout_values[0]);
       i++) {
    uint16_t v = timeout_values[i];
    bool valid = (v == 0 || saver == 0 || v >= saver + 60);
    if (!valid && v != cur)
      continue;
    if (v == cur) {
      sel = (uint16_t)timeout_dyn_count;
      found = true;
    }
    timeout_dyn_values[timeout_dyn_count++] = v;
    if (off > 0 && off + 1 < buf_size)
      buf[off++] = '\n';
    if (off < buf_size) {
      int w = snprintf(buf + off, buf_size - off, "%s", timeout_labels[i]);
      if (w > 0)
        off += (size_t)w;
    }
  }
  if (!found) /* cur outside the table (legacy): fall back to 5 min */
    sel = ui_index_of_u16(timeout_dyn_values, timeout_dyn_count, 300, 0);
  return sel;
}

static void timeout_dropdown_cb(lv_event_t *e) {
  lv_obj_t *dropdown = lv_event_get_target(e);
  uint16_t sel = lv_dropdown_get_selected(dropdown);
  if (sel >= timeout_dyn_count)
    return;
  uint16_t val = timeout_dyn_values[sel];
  uint16_t saver = settings_get_screensaver_timeout();
  /* Safety net (the offered list is already filtered): with both
   * timers enabled the session timeout must stay at least 1 min
   * above the screensaver.  Reject and revert; Off always allowed. */
  if (val != 0 && saver != 0 && val < saver + 60) {
    uint16_t cur = ui_index_of_u16(timeout_dyn_values, timeout_dyn_count,
                                   settings_get_session_timeout(), 0);
    lv_dropdown_set_selected(dropdown, cur);
    return;
  }
  settings_set_session_timeout(val);
  /* Reload (not a direct session_set_timeout) so the effective
   * timers re-apply the session > screensaver clamp. */
  session_lock_reload_settings();
}

static void timeout_back_cb(lv_event_t *e) {
  (void)e;
  destroy_timeout_page();
  ui_menu_show(security_menu);
}

static void show_timeout_page(void) {
  ui_menu_hide(security_menu);
  static char dyn_options[128];
  uint16_t sel = build_timeout_options(settings_get_screensaver_timeout(),
                                       settings_get_session_timeout(),
                                       dyn_options, sizeof(dyn_options));
  timeout_screen =
      ui_dropdown_page_create("Session Timeout", NULL, dyn_options, sel,
                              timeout_dropdown_cb, timeout_back_cb);
}

static void destroy_timeout_page(void) { ui_delete_obj(&timeout_screen); }

// ── Secure boot ──

static void secure_boot_return(void) {
  secure_boot_page_destroy();
  ui_menu_show(security_menu);
}

static void secure_boot_cb(void) {
  ui_menu_hide(security_menu);
  secure_boot_page_create(lv_screen_active(), secure_boot_return);
  secure_boot_page_show();
}

// ── Verify device state ──

// ── Wipe flash ──

static void wipe_flash_done(void) {
  /* Reached post-load via wallet settings -> device settings ->
   * security: the loaded key would otherwise survive the wipe in
   * RAM, so locking the session makes the erase effective
   * immediately.  Pre-login there is no session to lock; just
   * return to this menu. */
  if (key_is_loaded())
    session_lock_now();
  else
    ui_menu_show(security_menu);
}

// ── Check flash ──

static void check_flash_result(bool confirmed, void *user_data) {
  (void)user_data;
  if (!confirmed)
    return;
  lv_obj_t *progress = dialog_show_progress(
      "Check Flash", "Running filesystem check...", DIALOG_STYLE_OVERLAY);
#ifdef KERN_BARE_INIT
  int rc = bare_check_persist_fsck();
#else
  int rc = -1;
#endif
  if (progress)
    lv_obj_delete(progress);
  /* Manual-dismiss info dialogs for all outcomes: timed errors
   * vanished before the user could read them. */
  if (rc == 0 || rc == 1 || rc == 2) {
    dialog_show_info("Check Flash",
                     "Filesystem check completed successfully.\n\n"
                     "Power the device off and on again to mount persistent "
                     "storage. If the storage warning returns, use Wipe Flash.",
                     NULL, NULL, DIALOG_STYLE_OVERLAY);
  } else if (rc < 0) {
    dialog_show_info(
        "Check Flash",
        "Filesystem check unavailable in this build. Use Wipe Flash "
        "or repair/reformat cache partition via android recovery.",
        NULL, NULL, DIALOG_STYLE_OVERLAY);
  } else {
    dialog_show_info(
        "Check Flash",
        "Filesystem check failed. Use Wipe Flash or repair/reformat "
        "cache partition via android recovery.",
        NULL, NULL, DIALOG_STYLE_OVERLAY);
  }
}

static void check_flash_cb(void) {
  if (!session_data_is_volatile()) {
    dialog_show_info("Check Flash",
                     "Persistent storage is mounted. Filesystem check is only "
                     "needed after a storage mount failure.",
                     NULL, NULL, DIALOG_STYLE_OVERLAY);
    return;
  }
  dialog_show_confirm(
      "Run filesystem check?\n\n"
      "This checks the cache partition for errors and repairs them "
      "if possible. Your PIN and settings may be recovered. If the "
      "check fails, Wipe Flash (reformat) remains as fallback.",
      check_flash_result, NULL, DIALOG_STYLE_OVERLAY);
}

static void wipe_flash_cb(void) { wipe_flash_dialog_start(wipe_flash_done); }

// ── Menu ──

static void security_back_cb(void) {
  if (return_callback)
    return_callback();
}

static void rebuild_menu(void) {
  if (security_menu) {
    ui_menu_destroy(security_menu);
    security_menu = NULL;
  }
  security_menu = ui_menu_create(security_screen, "Security", security_back_cb);
  if (pin_is_configured()) {
    ui_menu_add_entry(security_menu, "PIN Settings", pin_settings_cb);
  } else {
    ui_menu_add_entry(security_menu, "Set Up PIN", setup_pin_cb);
  }
  ui_menu_add_entry(security_menu, "Session Timeout", show_timeout_page);
  ui_menu_add_entry(security_menu, "Check Flash", check_flash_cb);
  ui_menu_add_entry(security_menu, "Wipe Flash", wipe_flash_cb);
  ui_menu_set_entry_text_color(
      security_menu, ui_menu_get_entry_count(security_menu) - 1, error_color());
}

// ── Public lifecycle ──

void security_settings_page_create(lv_obj_t *parent, void (*return_cb)(void)) {
  session_cleanup_register(security_settings_page_destroy);
  security_menu = NULL;
  timeout_screen = NULL;
  return_callback = return_cb;
  security_screen = theme_create_page_container(parent);
  rebuild_menu();
}

void security_settings_page_show(void) { ui_menu_show(security_menu); }

void security_settings_page_destroy(void) {
  session_cleanup_unregister(security_settings_page_destroy);
  pin_settings_page_destroy();
  secure_boot_page_destroy();
  device_verify_page_destroy();
  destroy_timeout_page();
  if (security_menu) {
    ui_menu_destroy(security_menu);
    security_menu = NULL;
  }
  ui_delete_obj(&security_screen);
  return_callback = NULL;
}
