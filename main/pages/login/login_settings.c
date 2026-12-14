// Login Settings Page - Pre-login configuration (security, brightness,
// screensaver)

#include "login_settings.h"
#include "../../core/settings.h"
#include "../../ui/dropdown_page.h"
#include "../../ui/input_helpers.h"
#include "../../ui/menu.h"
#include "../../ui/nav.h"
#include "../../ui/session.h"
#include "../../ui/theme_widgets.h"
#include "../../utils/session_cleanup.h"
#include "../seedkeeper/seedkeeper_hub.h"
#include "../session_lock.h"
#include "../settings/firmware_update.h"
#include "../settings/self_test_page.h"
#include "security_settings.h"
#include <bsp/display.h>
#include <lvgl.h>
#include <stdio.h>

// -- Top-level settings menu --
static ui_menu_t *settings_menu = NULL;
static lv_obj_t *settings_screen = NULL;
static void (*return_callback)(void) = NULL;

// -- Brightness detail page --
static lv_obj_t *brightness_screen = NULL;
static lv_obj_t *brightness_slider = NULL;
static lv_obj_t *brightness_label = NULL;

// -- Screensaver detail page --
static lv_obj_t *screensaver_screen = NULL;

// Forward declarations
static void show_brightness_page(void);
static void destroy_brightness_page(void);
static void show_screensaver_page(void);
static void destroy_screensaver_page(void);

// ── Screen Brightness detail page ──

static void brightness_slider_cb(lv_event_t *e) {
  lv_obj_t *slider = lv_event_get_target(e);
  bsp_display_brightness_set(lv_slider_get_value(slider));
}

static void brightness_back_cb(lv_event_t *e) {
  (void)e;
  int32_t val = lv_slider_get_value(brightness_slider);
  settings_set_brightness((uint8_t)val);
  destroy_brightness_page();
  ui_menu_show(settings_menu);
}

static void show_brightness_page(void) {
  ui_menu_hide(settings_menu);

  brightness_screen = theme_create_page_container(lv_screen_active());

  ui_create_back_button(brightness_screen, brightness_back_cb);
  theme_create_page_title(brightness_screen, "Screen Brightness");

  uint8_t cur = settings_get_brightness();
  brightness_label = lv_label_create(brightness_screen);
  lv_label_set_text(brightness_label, "Brightness");
  lv_obj_set_style_text_font(brightness_label, theme_font_medium(), 0);
  lv_obj_set_style_text_color(brightness_label, primary_color(), 0);
  lv_obj_align(brightness_label, LV_ALIGN_CENTER, 0, -theme_min_touch_size());

  brightness_slider = lv_slider_create(brightness_screen);
  lv_slider_set_range(brightness_slider, BRIGHTNESS_MIN, 100);
  lv_slider_set_value(brightness_slider, cur, LV_ANIM_OFF);
  lv_obj_set_width(brightness_slider, LV_HOR_RES * 60 / 100);
  lv_obj_align(brightness_slider, LV_ALIGN_CENTER, 0, theme_button_spacing());
  theme_apply_slider(brightness_slider);

  lv_obj_add_event_cb(brightness_slider, brightness_slider_cb,
                      LV_EVENT_VALUE_CHANGED, NULL);
}

static void destroy_brightness_page(void) {
  ui_delete_obj(&brightness_screen);
  brightness_slider = NULL;
  brightness_label = NULL;
}

// ── Screensaver detail page ──

// Screensaver options: index → seconds (0=off)
static const uint16_t screensaver_values[] = {0, 60, 120, 180, 240, 300};
static const char *screensaver_labels[] = {"Off",   "1 min", "2 min",
                                           "3 min", "4 min", "5 min"};
/* Options actually offered (filtered list + index map), rebuilt per
 * page open: with both timers enabled the screensaver must stay at
 * least 1 min below the session timeout, so violating values are
 * not listed at all (select-then-snap-back was confusing).  The
 * current persisted value is always included, even if a legacy
 * combination violates the rule, so the page shows what is stored. */
static uint16_t screensaver_dyn_values[6];
static int screensaver_dyn_count = 0;

static uint16_t build_screensaver_options(uint16_t sess, uint16_t cur,
                                          char *buf, size_t buf_size) {
  screensaver_dyn_count = 0;
  size_t off = 0;
  uint16_t sel = 0;
  bool found = false;
  if (buf_size)
    buf[0] = '\0';
  for (size_t i = 0;
       i < sizeof(screensaver_values) / sizeof(screensaver_values[0]); i++) {
    uint16_t v = screensaver_values[i];
    bool valid = (v == 0 || sess == 0 || v + 60 <= sess);
    if (!valid && v != cur)
      continue;
    if (v == cur) {
      sel = (uint16_t)screensaver_dyn_count;
      found = true;
    }
    screensaver_dyn_values[screensaver_dyn_count++] = v;
    if (off > 0 && off + 1 < buf_size)
      buf[off++] = '\n';
    if (off < buf_size) {
      int w = snprintf(buf + off, buf_size - off, "%s", screensaver_labels[i]);
      if (w > 0)
        off += (size_t)w;
    }
  }
  if (!found) /* cur outside the table (legacy): fall back to 2 min */
    sel =
        ui_index_of_u16(screensaver_dyn_values, screensaver_dyn_count, 120, 0);
  return sel;
}

static void screensaver_dropdown_cb(lv_event_t *e) {
  lv_obj_t *dropdown = lv_event_get_target(e);
  uint16_t sel = lv_dropdown_get_selected(dropdown);
  if (sel >= screensaver_dyn_count)
    return;
  uint16_t val = screensaver_dyn_values[sel];
  uint16_t sess = settings_get_session_timeout();
  /* Safety net (the offered list is already filtered): with both
   * timers enabled the screensaver must stay at least 1 min below
   * the session timeout.  Reject and revert; Off always allowed. */
  if (val != 0 && sess != 0 && val + 60 > sess) {
    uint16_t cur =
        ui_index_of_u16(screensaver_dyn_values, screensaver_dyn_count,
                        settings_get_screensaver_timeout(), 0);
    lv_dropdown_set_selected(dropdown, cur);
    return;
  }
  settings_set_screensaver_timeout(val);
  /* Reload (not a direct session_set_screensaver_timeout) so the
   * effective timers re-apply the session > screensaver clamp. */
  session_lock_reload_settings();
}

static void screensaver_back_cb(lv_event_t *e) {
  (void)e;
  destroy_screensaver_page();
  ui_menu_show(settings_menu);
}

static void show_screensaver_page(void) {
  ui_menu_hide(settings_menu);
  static char dyn_options[96];
  uint16_t sel = build_screensaver_options(settings_get_session_timeout(),
                                           settings_get_screensaver_timeout(),
                                           dyn_options, sizeof(dyn_options));
  screensaver_screen =
      ui_dropdown_page_create("Screensaver", NULL, dyn_options, sel,
                              screensaver_dropdown_cb, screensaver_back_cb);
}

static void destroy_screensaver_page(void) {
  ui_delete_obj(&screensaver_screen);
}

// ── Security submenu ──

static void security_return_cb(void) {
  security_settings_page_destroy();
  ui_menu_show(settings_menu);
}

static void security_cb(void) {
  ui_menu_hide(settings_menu);
  security_settings_page_create(lv_screen_active(), security_return_cb);
  security_settings_page_show();
}

// ── Firmware update submenu ──

static void firmware_update_return_cb(void) {
  firmware_update_page_destroy();
  ui_menu_show(settings_menu);
}

static void firmware_update_cb(void) {
  ui_menu_hide(settings_menu);
  firmware_update_page_create(lv_screen_active(), firmware_update_return_cb);
  firmware_update_page_show();
}

// ── Self test ──

static void self_test_return_cb(void) {
  self_test_page_destroy();
  ui_menu_show(settings_menu);
}

static void self_test_cb(void) {
  ui_menu_hide(settings_menu);
  self_test_page_create(lv_screen_active(), self_test_return_cb);
  self_test_page_show();
}

// ── SeedKeeper ──

UI_NAV_SIMPLE_OPS(seedkeeper_hub_ops, seedkeeper_hub_page);

static void seedkeeper_cb(void) { ui_nav_push(&seedkeeper_hub_ops, NULL); }

// ── Category menu callbacks ──

static void brightness_cb(void) { show_brightness_page(); }

static void screensaver_cb(void) { show_screensaver_page(); }

static void settings_back_cb(void) {
  if (return_callback)
    return_callback();
}

// ── Public lifecycle ──

void login_settings_page_create(lv_obj_t *parent, void (*return_cb)(void)) {
  session_cleanup_register(login_settings_page_destroy);
  // Statics may dangle if session expiry cleaned the screen while a detail
  // page was open; drop them so destroy doesn't delete freed objects.
  settings_menu = NULL;
  brightness_screen = NULL;
  brightness_slider = NULL;
  brightness_label = NULL;
  screensaver_screen = NULL;
  return_callback = return_cb;
  settings_screen = theme_create_page_container(parent);
  settings_menu =
      ui_menu_create(settings_screen, "Device Settings", settings_back_cb);
  ui_menu_add_entry(settings_menu, "Security", security_cb);
  ui_menu_add_entry(settings_menu, "Screen Brightness", brightness_cb);
  ui_menu_add_entry(settings_menu, "Screensaver", screensaver_cb);
  ui_menu_add_entry(settings_menu, "Self Test", self_test_cb);
  ui_menu_add_entry(settings_menu, "SeedKeeper", seedkeeper_cb);
}

void login_settings_page_show(void) { ui_menu_show(settings_menu); }

void login_settings_page_hide(void) { ui_menu_hide(settings_menu); }

void login_settings_page_destroy(void) {
  session_cleanup_unregister(login_settings_page_destroy);
  seedkeeper_hub_page_destroy();
  security_settings_page_destroy();
  self_test_page_destroy();
  destroy_brightness_page();
  destroy_screensaver_page();
  if (settings_menu) {
    ui_menu_destroy(settings_menu);
    settings_menu = NULL;
  }
  ui_delete_obj(&settings_screen);
  return_callback = NULL;
}
