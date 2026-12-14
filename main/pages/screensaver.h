#ifndef SCREENSAVER_H
#define SCREENSAVER_H

#include <lvgl.h>

typedef void (*screensaver_dismiss_cb_t)(void);

/* `hint` (NULL for none) is shown under the logo so the lock face is
 * distinguishable from the plain inactivity overlay. */
void screensaver_create(lv_obj_t *parent, screensaver_dismiss_cb_t dismiss_cb,
                        const char *hint);
void screensaver_destroy(void);
/* Destroy without restoring panel brightness (dev-expiry blanking:
 * the panel must stay dark through the lock-face creation that
 * follows; the later dismiss path restores as usual). */
void screensaver_destroy_quiet(void);
/* Dismiss like a tap does: destroy, then invoke the dismiss callback
 * (lock-face recreation of the PIN/login gate). */
void screensaver_dismiss(void);
bool screensaver_is_active(void);
/* Stop the logo fade cycle without destroying the screensaver
 * (dev-expiry blanking: no more frames/commits to reapply levels). */
void screensaver_stop_animation(void);

#endif /* SCREENSAVER_H */
