#include "battery.h"
#include "theme.h"
#include <bsp/pmic.h>
#include <stdio.h>

/* Refresh often enough that plugging/unplugging the charger shows
 * in the icon within a couple of seconds (the power-off dialog
 * reads VBUS synchronously and is instant by comparison).  Each
 * update is a handful of sysfs/I2C reads. */
#define BATTERY_REFRESH_MS 2000
#define BATTERY_LOW_MV 3500
#define BATTERY_LOW_CLEAR_MV 3600

static void battery_update(lv_obj_t *label) {
  uint8_t pct;
  if (bsp_pmic_get_battery_percent(&pct) != ESP_OK) {
    /* Voltage-only board: no icon at all until the pack is nearly empty. A
       transparent one would still occupy a flex slot and wrap the header. */
    static bool low = false;
    uint16_t mv;
    if (bsp_pmic_get_battery_mv(&mv) == ESP_OK)
      low = low ? mv < BATTERY_LOW_CLEAR_MV : mv <= BATTERY_LOW_MV;
    lv_label_set_text(label, LV_SYMBOL_BATTERY_EMPTY);
    lv_obj_set_style_text_color(label, error_color(), 0);
    if (low)
      lv_obj_clear_flag(label, LV_OBJ_FLAG_HIDDEN);
    else
      lv_obj_add_flag(label, LV_OBJ_FLAG_HIDDEN);
    return;
  }
  bsp_pmic_chg_t chg = BSP_PMIC_CHG_DISCHARGING;
  bsp_pmic_get_charge_status(&chg);

  const char *battery_icon;
  lv_color_t color;
  if (pct >= 76) {
    battery_icon = LV_SYMBOL_BATTERY_FULL;
    color = good_color();
  } else if (pct >= 40) {
    battery_icon = LV_SYMBOL_BATTERY_3;
    color = primary_color();
  } else if (pct >= 20) {
    battery_icon = LV_SYMBOL_BATTERY_2;
    color = highlight_color();
  } else if (pct >= 5) {
    battery_icon = LV_SYMBOL_BATTERY_1;
    color = error_color();
  } else {
    battery_icon = LV_SYMBOL_BATTERY_EMPTY;
    color = error_color();
  }

  /* Charge bolt whenever external power is attached and the gauge
   * is not reporting "absent": a full battery on a charger reports
   * FULL (and some mainline fuel gauges report garbage/Discharging
   * while plugged in), which previously hid the bolt even with the
   * cable connected.  On platforms without VBUS detection
   * (simulator) this falls back to the charge status alone. */
  bool plugged = bsp_pmic_is_vbus_present();
  char buf[16];
  if (chg == BSP_PMIC_CHG_CHARGING ||
      (plugged && chg != BSP_PMIC_CHG_ABSENT)) {
    snprintf(buf, sizeof(buf), "%s %s", battery_icon, LV_SYMBOL_CHARGE);
    color = good_color();
    lv_label_set_text(label, buf);
  } else {
    lv_label_set_text(label, battery_icon);
  }
  lv_obj_set_style_text_color(label, color, 0);
}

static void battery_timer_cb(lv_timer_t *t) {
  battery_update(lv_timer_get_user_data(t));
}

static void battery_label_deleted_cb(lv_event_t *e) {
  lv_timer_t *timer = lv_event_get_user_data(e);
  lv_timer_delete(timer);
}

lv_obj_t *ui_battery_create(lv_obj_t *parent) {
  if (!bsp_pmic_is_available())
    return NULL;

  lv_obj_t *label = lv_label_create(parent);
  lv_obj_set_style_text_font(label, theme_font_small(), 0);

  battery_update(label);

  lv_timer_t *timer =
      lv_timer_create(battery_timer_cb, BATTERY_REFRESH_MS, label);
  lv_obj_add_event_cb(label, battery_label_deleted_cb, LV_EVENT_DELETE, timer);

  return label;
}
