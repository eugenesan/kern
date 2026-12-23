// Session lock — inactivity screensaver and lock/power-off routing

#include "session_lock.h"
#include "../core/nvs_secure.h"
#include "../core/pin.h"
#include "../core/settings.h"
#include "../core/wallet.h"
#include "../ui/dialog.h"
#include "../ui/display_cleanup.h"
#include "../ui/session.h"
#include "../utils/session_cleanup.h"
#include "../utils/worker_task.h"
#include "disclaimer.h"
#include "login/login.h"
#include "pin/pin_page.h"
#include "screensaver.h"
#include <bsp/display.h>
#include <bsp/pmic.h>
#include <esp_log.h>
#include <sys/stat.h>
#ifdef ESP_PLATFORM
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#endif

static const char *TAG = "SESSION_LOCK";

static bool device_locked = false;

/* Dev-expiry blanking only: session_lock_now()'s internal teardown
 * uses the quiet screensaver destroy (no brightness restore) so the
 * panel stays dark through lock-face creation instead of flashing
 * the underlying page lit for a frame. */
static bool lock_keep_blank = false;

static void login_now(void) { login_page_create(lv_screen_active()); }

// Gating the login page rather than boot itself keeps the disclaimer
// unskippable: an idle timeout at the dialog locks the device, and the login
// page it eventually returns to is behind the same gate.
static void unlock_finished(void) {
  device_locked = false;
  disclaimer_gate(login_now);
}

// ---------------------------------------------------------------------------
// One-time migration: a PIN stored in plaintext NVS (set before storage
// encryption existed) survives reflashing, since flashing never erases the
// nvs partition. A stored PIN implies encrypted NVS, so after a successful
// unlock the user must re-run PIN setup through the encryption provisioning;
// declining removes the PIN.
// ---------------------------------------------------------------------------

static bool migration_pending(void) {
#ifdef ESP_PLATFORM
  return pin_is_configured() && !nvs_secure_is_encrypted();
#else
  /* No enrolled NVS encryption on this platform: a PIN stored
   * without it is the normal state, not a migration candidate
   * (this prompt would otherwise fire on every unlock). */
  return false;
#endif
}

// Declining the migration is meant to leave the device with no PIN. If the
// removal fails the PIN is still set, so say so rather than letting the user
// believe it is gone, and say it last: the login page would cover it.
static void finish_without_pin(void) {
  esp_err_t err = pin_remove();
  unlock_finished();
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "PIN removal failed: %s", esp_err_to_name(err));
    dialog_show_error_timeout("Could not remove the PIN - it is still set",
                              NULL, 0);
  }
}

static void migration_setup_done(void) {
  pin_page_destroy();
  unlock_finished();
}

static void migration_setup_cancel(void) {
  pin_page_destroy();
  finish_without_pin();
}

static void migration_confirm_result(bool confirmed, void *user_data) {
  (void)user_data;
  if (!confirmed) {
    finish_without_pin();
    return;
  }
  pin_page_create(lv_screen_active(), PIN_PAGE_SETUP, migration_setup_done,
                  migration_setup_cancel);
}

static void post_unlock_cb(void) {
  pin_page_destroy();
  if (migration_pending()) {
    dialog_show_confirm(
        "Storage encryption upgrade\n\n"
        "This firmware stores the PIN in encrypted storage. Your PIN was "
        "saved by an older version and must be set up again.\n\n"
        "Declining removes the PIN.",
        migration_confirm_result, NULL, DIALOG_STYLE_FULLSCREEN);
    return;
  }
  unlock_finished();
}

static void lock_dismissed_cb(void) {
  if (pin_is_configured()) {
    pin_page_create(lv_screen_active(), PIN_PAGE_UNLOCK, post_unlock_cb, NULL);
  } else {
    unlock_finished();
  }
}

#ifdef ESP_PLATFORM
/* Left alone below the scrub's own frame: an interrupt saves the interrupted
 * context on this stack before switching to the ISR stack. */
#define STACK_SCRUB_MARGIN 1024
/* FreeRTOS's tskSTACK_FILL_BYTE: the overflow canary at the stack's end and
 * the high-water mark both expect it. */
#define STACK_SCRUB_FILL 0xa5

/* Below the live frames, the calling task's stack still holds what deeper
 * calls left there: words, entropy and keys from mnemonic entry, signing or
 * key derivation. Nothing else ever overwrites it. */
static void __attribute__((noinline)) scrub_unused_stack(void) {
  uint8_t here;
  uintptr_t end = (uintptr_t)&here;
  volatile uint8_t *p = (volatile uint8_t *)xTaskGetStackStart(NULL);
  if (!p || end <= (uintptr_t)p + STACK_SCRUB_MARGIN)
    return;
  end -= STACK_SCRUB_MARGIN;
  while ((uintptr_t)p < end)
    *p++ = STACK_SCRUB_FILL;
}
#else
static void scrub_unused_stack(void) {}
#endif

static bool power_dialog_armed = false;
static uint16_t power_dialog_saved_session_sec = 0;

void session_power_dialog_begin(void) {
  if (power_dialog_armed)
    return;
  uint16_t saver = session_get_screensaver_timeout();
  if (!saver)
    return; /* screensaver off: leave the session timeout unchanged */
  power_dialog_saved_session_sec = session_get_timeout();
  power_dialog_armed = true;
  session_set_timeout(saver);
}

void session_power_dialog_end(void) {
  if (!power_dialog_armed)
    return;
  power_dialog_armed = false;
  session_set_timeout(power_dialog_saved_session_sec);
}

void session_lock_now(void) {
  session_power_dialog_end();
  // A locked device may still have a partially entered PIN to discard.
  device_locked = true;
  // Tear down a plain screensaver before cleaning the screen, otherwise its
  // statics would dangle and the lock-face create below would touch freed
  // objects.
  if (lock_keep_blank)
    screensaver_destroy_quiet();
  else
    screensaver_destroy();
  // Workers never call LVGL. Join them before deleting poll timers or buffers.
  worker_task_wait();
  session_cleanup_run();
  wallet_unload();
  lv_obj_clean(lv_screen_active());
  ui_display_scrub();
  screensaver_create(lv_screen_active(), lock_dismissed_cb,
                     pin_is_configured() ? "Locked" : "Unloaded");
  // Finish the clean frame before attempting power-off (USB can keep us on).
  lv_obj_invalidate(lv_screen_active());
  lv_refr_now(NULL);
  scrub_unused_stack();
}

void session_lock_dismiss(void) {
  screensaver_destroy();
  lock_dismissed_cb();
}

static void session_expired_handler(void) {
#if !defined(KERN_DEV_FILES)
  session_lock_now();
  /* Release builds power off at expiry (USB can keep us on; the
   * lock face is already rendered). */
  if (bsp_pmic_can_power_off())
    bsp_pmic_power_off();
#else
  /* Dev builds stay locked but dark (full panel blank) instead of
   * powering off mid-test-loop (a timed power-off would wedge the
   * test loop: the device simply vanishes).  Blank FIRST and keep
   * the panel dark through session_lock_now: its internal teardown
   * normally restores brightness and repaints the underlying page,
   * flashing the lit main frame before the blank lands
   * (lock_keep_blank = quiet teardown, no restore writes, so the
   * backlight driver's internal level stays 0 for the led-first
   * wake).  Stop the new lock-face animation last so no further
   * commits land; tap/power wakes via the normal dismiss path,
   * with the frozen lock frame still underneath. */
  bsp_display_backlight_off();
  lock_keep_blank = true;
  session_lock_now();
  lock_keep_blank = false;
  screensaver_stop_animation();
#endif
}

static void screensaver_trigger_handler(void) {
  if (screensaver_is_active())
    return;
  screensaver_create(lv_screen_active(), NULL, NULL);
}

void session_screensaver_toggle(void) {
  if (screensaver_is_active())
    /* Go through dismiss (not bare destroy) so the lock face's
     * callback recreates the PIN/login gate underneath. */
    screensaver_dismiss();
  else
    screensaver_trigger_handler();
}

void session_lock_reload_settings(void) {
  uint16_t saver = settings_get_screensaver_timeout();
  uint16_t sess = settings_get_session_timeout();
  session_set_screensaver_timeout(saver);
  /* Session expiry must follow the screensaver by at least a
   * minute: locking at/before it would tear down the blanked
   * screensaver state mid-cycle (and the screensaver would never
   * properly engage).  Clamp the effective session timeout to at
   * least screensaver + 1 min when both are enabled; the persisted
   * setting is left untouched.  The dropdowns reject combinations
   * violating this in either direction (see login_settings.c /
   * security_settings.c); this clamp covers legacy persisted
   * combinations. */
  if (sess != 0 && saver != 0 && sess < saver + 60)
    sess = saver + 60;
  session_set_timeout(sess);
}

void session_lock_init(void) {
  session_init(screensaver_trigger_handler, session_expired_handler);
  session_lock_reload_settings();
}

bool session_data_is_volatile(void) {
  struct stat st;
  return stat("/data/.kern-volatile", &st) == 0;
}

static bool volatile_warned = false;

void session_warn_data_volatile_once(void) {
  if (volatile_warned || !session_data_is_volatile())
    return;
  volatile_warned = true;
  dialog_show_info(
      "Storage warning",
      "The data partition could not be mounted. This session is "
      "running on volatile RAM storage: your PIN and settings will "
      "not be saved and will be lost on reboot.\n\n"
      "To restore persistent storage, try Check Flash in Device "
      "Settings > Security; if that fails, use Wipe Flash there or "
      "repair/reformat cache partition via android recovery.",
      NULL, NULL, DIALOG_STYLE_OVERLAY);
}

void session_lock_boot_gate(lv_obj_t *screen) {
  if (pin_is_configured()) {
    device_locked = true;
    pin_page_create(screen, PIN_PAGE_UNLOCK, post_unlock_cb, NULL);
  } else {
    unlock_finished();
  }
}
