/* The "Check your desktop" card of the Welcome window: the Linux replacement
 * for the Accessibility permission of the Mac. Four live checks, each with a
 * status dot: an X11 session, a free mouse mode shortcut, a compositor for the
 * overlay and a visible tray icon. */
#ifndef I3M_UI_WELCOME_CHECKS_H
#define I3M_UI_WELCOME_CHECKS_H

#include "help_parts.h"

/* The content of the card; it follows the model for as long as it lives.
 * `window` is the one that records the new shortcut. */
GtkWidget *welcome_checks_new(GtkWindow *window);

/* Something keeps i3-mouse from working: a session problem or a taken shortcut.
 * A missing compositor or tray icon does not count. */
bool welcome_checks_blocking(void);

#endif
