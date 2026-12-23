#include "power.h"

#include "../pages/session_lock.h"
#include "../utils/worker_task.h"
#include "dialog.h"
#include "theme_widgets.h"

#include <bsp/pmic.h>
#include <device_verify.h>
#include <esp_log.h>
#include <esp_system.h>
#include <lvgl.h>
#include <stdio.h>
#include <string.h>

static void power_lock_cb(void *user_data) {
  (void)user_data;
  session_lock_now();
}

/* Power-off confirmation with a light device fingerprint.
 *
 * Tapping Yes powers off immediately -- emergency shutdown is never
 * blocked by measurement.  While the dialog is up, a worker runs
 * the stable-input measurement (aboot/boot/recovery logical
 * hashes, kern files, lock) and the
 * whole-device fingerprint -- words + full hash -- plus the
 * recovery and kern-files values are written into the dialog text
 * for the user to note down; next boot's Analyze Device run
 * (or a light check against the note) compares.  The dialog is
 * created with a placeholder of identical shape so the box and
 * buttons never move.  Tapping Yes first joins the worker via
 * session_lock_now(), so no LVGL object is touched after the
 * screen is cleaned. */

#define TASK_STACK_SIZE 16384
#define POLL_MS 100
#define MEASURE_TIMEOUT_MS 20000

static bool s_unload_key = false;
static lv_obj_t *s_msg_label = NULL;
static lv_timer_t *s_poll = NULL;
static volatile bool s_done = false;
static bool s_running = false;

/* USB/charger state sampled when the dialog opens: consistent for
 * the placeholder and the final text so the box height never jumps. */
static bool s_vbus_present = false;

static uint8_t s_global_sha[32];
static uint8_t s_recovery_sha[32];
static uint8_t s_kern_files_sha[32];
static int s_measure_rc = -1;

/* Weak platform hooks: defined by components/nexus5/platform/. */
extern int device_verify_light_fingerprint(uint8_t global_sha[32],
                                           uint8_t recovery_sha[32],
                                           uint8_t kern_files_sha[32],
                                           int *kern_file_count)
    __attribute__((weak));
extern void device_verify_words4(const uint8_t sha[32], char w1[32],
                                 char w2[32], char w3[32], char w4[32])
    __attribute__((weak));

static void measure_work(void) {
  memset(s_global_sha, 0, sizeof(s_global_sha));
  memset(s_recovery_sha, 0, sizeof(s_recovery_sha));
  memset(s_kern_files_sha, 0, sizeof(s_kern_files_sha));
  ESP_LOGI("POWER", "light fingerprint start");
  if (device_verify_light_fingerprint)
    s_measure_rc = device_verify_light_fingerprint(s_global_sha, s_recovery_sha,
                                                   s_kern_files_sha, NULL);
  ESP_LOGI("POWER", "light fingerprint rc=%d", s_measure_rc);
}

/* Warning block shown when USB/charger power is attached: the
 * power-off wipe path reboots warm into recovery, and with a cable
 * attached the bootloader can instead take the charger-boot path
 * (Android charge daemon, RAM preserved across the warm reset), so
 * the wipe may not run as expected.  The placeholder in
 * ui_power_off_show_confirm() reserves the same lines. */
static const char *vbus_warning(void) {
  return s_vbus_present
             ? "#FF0000 WARNING:#\n"
               "USB power detected. Disconnect it to prevent\n"
               "warm boot memory leakage.\n\n"
             : "";
}

static void format_fingerprint(void) {
  char text[512];
  char g1[32] = "", g2[32] = "", g3[32] = "", g4[32] = "";

  if (s_measure_rc != 0 || !device_verify_words4) {
    snprintf(text, sizeof(text),
             "Power off?\n\n"
             "%s"
             "Device Fingerprint:\n"
             "unavailable\n"
             "#808080 Details: About > Analyze Device#\n\n"
             "Note: This device will reboot to wipe memory before "
             "powering down.",
             vbus_warning());
    if (s_msg_label)
      lv_label_set_text(s_msg_label, text);
    return;
  }
  device_verify_words4(s_global_sha, g1, g2, g3, g4);
  /* Four words (~44 bits, independent slices) in green on their
   * own line (header + words do not fit one line); referral in
   * gray, short enough to stay on one line.  Confirm labels have
   * recolor enabled; #00FF00/#808080 are theme green/gray.  A
   * runtime match proves nothing -- the trusted check is the
   * RAM-booted Analyze run (design §11). */
  snprintf(text, sizeof(text),
           "Power off?\n\n"
           "%s"
           "Device Fingerprint:\n"
           "#00FF00 %s %s %s %s#\n"
           "#808080 Details: About > Analyze Device#\n\n"
           "Note: This device will reboot to wipe memory before "
           "powering down.",
           vbus_warning(), g1, g2, g3, g4);
  if (s_msg_label)
    lv_label_set_text(s_msg_label, text);
}

static void fingerprint_stop(void) {
  session_power_dialog_end();
  if (s_poll) {
    lv_timer_del(s_poll);
    s_poll = NULL;
  }
  if (s_running) {
    worker_task_wait();
    s_running = false;
  }
  s_msg_label = NULL;
}

static uint32_t s_poll_elapsed_ms = 0;

static void poll_cb(lv_timer_t *timer) {
  (void)timer;
  if (!s_done) {
    s_poll_elapsed_ms += POLL_MS;
    if (s_poll_elapsed_ms >= MEASURE_TIMEOUT_MS) {
      /* Worker stuck (e.g. blocking read): give up on the
       * fingerprint.  The dialog stays usable; Yes still powers
       * off (session_lock_now joins whatever remains). */
      if (s_poll) {
        lv_timer_del(s_poll);
        s_poll = NULL;
      }
      s_measure_rc = -2;
      format_fingerprint();
    }
    return;
  }
  /* Stop the timer and join the worker, but keep the label handle:
   * format_fingerprint() writes through it. */
  if (s_poll) {
    lv_timer_del(s_poll);
    s_poll = NULL;
  }
  if (s_running) {
    worker_task_wait();
    s_running = false;
  }
  format_fingerprint();
}

static void power_off_now(void) {
  bool unload_key = s_unload_key;
  fingerprint_stop();
  /* The dialog root is deleted by the confirm callback before this
   * runs; session_lock_now() joins any still-running worker before
   * cleaning the screen. */
  session_lock_now();

  if (bsp_pmic_power_off() != ESP_OK) {
    if (unload_key) {
      esp_restart();
    } else {
      // Nothing was loaded: put the user back on the gate page they came
      // from instead of leaving them on the lock face.
      session_lock_dismiss();
      dialog_show_error_timeout("Power off failed", NULL, 2000);
    }
  }
}

static void power_confirmed_cb(bool confirmed, void *user_data) {
  (void)user_data;
  if (!confirmed) {
    fingerprint_stop();
    return;
  }
  /* Dialog is already deleted by confirm_finish; the label handle
   * must not be touched again.  Joining happens in session_lock_now. */
  s_msg_label = NULL;
  if (s_poll) {
    lv_timer_del(s_poll);
    s_poll = NULL;
  }
  power_off_now();
}

void ui_power_off_confirmed_cb(bool confirmed, void *user_data) {
  /* Entry point retained for existing callers: the power buttons now
   * raise the fingerprint dialog via ui_power_off_show_confirm().
   * A direct confirm here powers off immediately. */
  (void)confirmed;
  s_unload_key = (user_data != NULL);
  power_off_now();
}

void ui_power_off_show_confirm(void *user_data) {
  static char msg_buf[512];
  const char *msg;

  s_unload_key = (user_data != NULL);
  s_vbus_present = bsp_pmic_is_vbus_present();
  s_measure_rc = -1;
  s_done = false;
  s_running = false;
  s_poll_elapsed_ms = 0;
  /* Reserve the final fingerprint's space up front: the overlay
   * box is fitted to its creation text, so creating with a short
   * placeholder would let the buttons be overrun when the longer
   * text lands.  The placeholder uses worst-case word lengths
   * (8 chars each, the BIP39 maximum) so the fitted height covers
   * every word combination, wrapped or not. */
  /* Same line shape as format_fingerprint(), including the USB
   * warning block when sampled present, so the fitted box height
   * matches the final text. */
  snprintf(msg_buf, sizeof(msg_buf),
           "%s\n\n"
           "%s"
           "Device Fingerprint:\n"
           "aaaaaaaa aaaaaaaa aaaaaaaa aaaaaaaa\n"
           "#808080 Details: About > Analyze Device#\n\n"
           "Note: This device will reboot to wipe memory before "
           "powering down.",
           bsp_pmic_can_power_off() ? "Power off?" : "Unload key and reboot?",
           vbus_warning());
  msg = msg_buf;
  /* While the dialog is up, the session timer runs at the
   * screensaver timeout (see session_power_dialog_begin); cancel,
   * Lock and confirm all restore it via fingerprint_stop() /
   * session_lock_now(). */
  session_power_dialog_begin();
  /* Reuse the standard confirm dialog; the message label is updated
   * in place once the light fingerprint lands. */
  dialog_show_confirm_ex3(msg, power_confirmed_cb, power_lock_cb, "Lock", NULL,
                          DIALOG_STYLE_OVERLAY, &s_msg_label);
  ESP_LOGI("POWER", "power dialog up label=%p hook=%p vbus=%d",
           (void *)s_msg_label, (void *)device_verify_light_fingerprint,
           s_vbus_present ? 1 : 0);
  if (device_verify_light_fingerprint &&
      worker_task_start_io("power_verify", TASK_STACK_SIZE, measure_work,
                           &s_done)) {
    s_running = true;
    s_poll = lv_timer_create(poll_cb, POLL_MS, NULL);
    ESP_LOGI("POWER", "worker started");
  } else {
    ESP_LOGW("POWER", "worker not started; showing unavailable");
    format_fingerprint();
  }
}
