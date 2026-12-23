// Inactivity monitoring — screensaver overlay and session lock

#ifndef SESSION_H
#define SESSION_H

#include <stdbool.h>
#include <stdint.h>

typedef void (*session_expired_cb_t)(void);
typedef void (*session_screensaver_cb_t)(void);

/* Create the 1s inactivity timer. Call once at boot, after LVGL is up. */
void session_init(session_screensaver_cb_t saver_cb,
                  session_expired_cb_t expired_cb);

/* Inactivity before the screensaver overlay appears. 0 = off. */
void session_set_screensaver_timeout(uint16_t sec);

/* Inactivity before the session expires (device locks). 0 = off. */
void session_set_timeout(uint16_t sec);

/* Effective timeouts in seconds (0 = off), for save/restore around
 * dialogs that temporarily re-arm the session timer. */
uint16_t session_get_screensaver_timeout(void);
uint16_t session_get_timeout(void);

/* True while the screensaver overlay is up (inactivity past the
 * screensaver timeout, cleared on activity).  Lets the port's main
 * loop drop to its dark-screen polling tier. */
bool session_screensaver_active(void);

/* Record port-side activity (e.g. a physical power button read
 * directly by the port's main loop, bypassing LVGL indev) so the
 * screensaver/session timers treat it as user activity. */
void session_activity(void);

#endif // SESSION_H
