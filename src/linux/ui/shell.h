/* What app.c, tray.c, icons.c and render.c share and the windows don't need:
 * the GTK set-up, the tray icon and the icon files made at startup. */
#ifndef I3M_UI_SHELL_H
#define I3M_UI_SHELL_H

#include "../draw.h"
#include "ui.h"

/* ---- app.c ---- */

/* Opens the display and prepares GTK for libadwaita. False without a display. */
bool ui_gtk_init(void);
/* The application for --render-ui: registered, but without the single-copy
 * guard, so it runs next to a copy of i3-mouse. False without a display. */
bool ui_app_for_render(void);
/* Not resizable, and floating in i3 at its own size, which grows with the
 * text when Xft.dpi is above 96. Before presenting it. */
void ui_set_fixed_size(GtkWindow *w);
/* What opening the app shows: Settings, or Welcome when setup is needed. */
void ui_activate(void);
void ui_toggle_cheat_sheet(void);

/* ---- tray.c: the StatusNotifierItem and its com.canonical.dbusmenu menu ---- */

void tray_start(void);   /* follows the model from now on, "Show tray icon" included */
void tray_stop(void);

/* ---- icons.c ---- */

/* Writes the tray glyphs as symbolic SVG icons and the app icon into a theme
 * folder under $XDG_RUNTIME_DIR, adds it to GTK's icon theme and returns it
 * (the tray's IconThemePath). Once per process. */
const char *icons_install(void);
void        icons_remove(void);                           /* on quit: what icons_install wrote */
const char *icons_glyph_name(draw_glyph_kind g);          /* "local.i3mouse-idle-symbolic" */
/* The glyph as StatusNotifierItem pixmaps, a(iiay) in several sizes, light
 * for dark bars. Owned by icons.c. */
GVariant   *icons_glyph_pixmaps(draw_glyph_kind g);

#endif
