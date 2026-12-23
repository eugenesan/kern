// Session lock — inactivity screensaver and lock/power-off routing shared by
// the device (main.c) and simulator (main_sim.c) entry points

#ifndef SESSION_LOCK_H
#define SESSION_LOCK_H

#include <lvgl.h>

/* Wire inactivity monitoring (screensaver + session lock). Call once at boot
 * with the LVGL lock held, after settings_init() and pin_init(). */
void session_lock_init(void);

/* Tear down sensitive state and render the lock face before shutdown/reboot.
 * Call on the LVGL thread. Does not itself power off the device. */
void session_lock_now(void);

/* Leave the lock face rendered by session_lock_now() and show the gate again
 * (PIN unlock or login), as a tap on the lock face would. */
void session_lock_dismiss(void);

/* Toggle the plain screensaver (blank/unblank): destroys it if it is
 * up (revealing the lock face or previous page underneath), otherwise
 * engages it.  For the port's physical power button.  LVGL thread. */
void session_screensaver_toggle(void);

/* Show the boot gate on `screen`: PIN unlock page if a PIN is configured,
 * otherwise the login page. */
void session_lock_boot_gate(lv_obj_t *screen);

/* True when /data is volatile ramfs (bare persist mount failed, or
 * persist=ramfs was requested): PIN/settings will not survive a
 * reboot.  Detected via the marker bare_init leaves on the ramfs. */
bool session_data_is_volatile(void);

/* Show the volatile-storage warning dialog once per boot (no-op when
 * storage is persistent or the warning was already shown).  Call
 * from the login/home main-screen creators.  LVGL thread. */
void session_warn_data_volatile_once(void);

/* Re-sync session/screensaver timeouts from settings. Call after NVS content
 * is replaced wholesale (encryption provisioning wipes settings). */
void session_lock_reload_settings(void);

/* Power-dialog session guard: while the power-off confirmation is up,
 * arm the session timeout to the screensaver timeout (when the
 * screensaver is enabled) so an abandoned dialog locks/powers off
 * promptly instead of leaving the wallet unlocked behind it.
 * session_power_dialog_end() restores the previous timeout; it is
 * also called from session_lock_now() so every exit path restores. */
void session_power_dialog_begin(void);
void session_power_dialog_end(void);

#endif // SESSION_LOCK_H
