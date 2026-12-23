// Inactivity monitoring — screensaver overlay and session lock

#include "session.h"
#include <lvgl.h>

static session_screensaver_cb_t screensaver_cb = NULL;
static session_expired_cb_t expired_cb = NULL;
static uint32_t screensaver_ms = 0;
static uint32_t session_ms = 0;
static bool expired_fired = false;
static bool screensaver_fired = false;

bool session_screensaver_active(void) { return screensaver_fired; }

/* Port-supplied activity (physical buttons read directly by the
 * port's main loop, bypassing LVGL indev): the timer below takes
 * the more recent of LVGL indev activity and port activity, so a
 * power-button wake doesn't immediately re-expire. */
static uint32_t port_activity_tick = 0;
static bool port_activity_valid = false;

void session_activity(void) {
  port_activity_tick = lv_tick_get();
  port_activity_valid = true;
}

static void session_timer_cb(lv_timer_t *timer) {
  (void)timer;
  uint32_t inactive = lv_display_get_inactive_time(NULL);
  if (port_activity_valid) {
    uint32_t pe = lv_tick_elaps(port_activity_tick);
    if (pe < inactive)
      inactive = pe;
  }

  if (session_ms && expired_cb && inactive >= session_ms) {
    if (!expired_fired) {
      expired_fired = true;
      expired_cb();
    }
    return;
  }
  expired_fired = false;

  if (screensaver_ms && screensaver_cb && inactive >= screensaver_ms) {
    if (!screensaver_fired) {
      screensaver_fired = true;
      screensaver_cb();
    }
    return;
  }
  screensaver_fired = false;
}

void session_init(session_screensaver_cb_t saver_cb,
                  session_expired_cb_t exp_cb) {
  screensaver_cb = saver_cb;
  expired_cb = exp_cb;
  lv_timer_create(session_timer_cb, 1000, NULL);
}

void session_set_screensaver_timeout(uint16_t sec) {
  screensaver_ms = (uint32_t)sec * 1000;
  // A timeout change counts as activity so shrinking below the accrued
  // inactivity can't fire on the next tick.
  lv_display_trigger_activity(NULL);
}

void session_set_timeout(uint16_t sec) {
  session_ms = (uint32_t)sec * 1000;
  lv_display_trigger_activity(NULL);
}

uint16_t session_get_screensaver_timeout(void) {
  return (uint16_t)(screensaver_ms / 1000);
}

uint16_t session_get_timeout(void) { return (uint16_t)(session_ms / 1000); }
