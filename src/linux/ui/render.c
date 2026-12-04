/* i3-mouse --render-ui DIR: draws every window into PNG files, in light and
 * dark, for checking a layout without clicking through the app and for the
 * screenshots in docs/. The file names are those of src/macos/ui/Render.swift,
 * so `make shots` copies the same README images on both platforms. */
#include <glib/gstdio.h>
#include <stdio.h>
#include <string.h>

#include "../../engine.h"
#include "model.h"
#include "shell.h"

#define SCALE 2               /* twice the size, like the Retina renders of the Mac app */
#define SETTLE_MS 250         /* after the first frame: icons load, labels wrap */
#define GIVE_UP_MS 5000

static gboolean keep_awake(gpointer data)
{
    (void)data;
    return G_SOURCE_CONTINUE;
}

static void painted(GdkFrameClock *clock, gpointer frames)
{
    (void)clock;
    (*(int *)frames)++;
}

/* Shows the window and runs the loop until it has drawn and settled. Fixed
 * size, so that i3 floats it at its own size instead of tiling it. */
static bool show_and_settle(GtkWindow *w)
{
    ui_set_fixed_size(w);
    gtk_window_present(w);
    int frames = 0;
    gulong handler = 0;
    GdkFrameClock *clock = NULL;
    guint awake = g_timeout_add(16, keep_awake, NULL);
    gint64 start = g_get_monotonic_time(), drawn = 0;
    for (;;) {
        g_main_context_iteration(NULL, TRUE);
        gint64 now = g_get_monotonic_time();
        if (!clock && gtk_widget_get_mapped(GTK_WIDGET(w))) {
            clock = gtk_widget_get_frame_clock(GTK_WIDGET(w));
            if (clock) handler = g_signal_connect(clock, "after-paint", G_CALLBACK(painted), &frames);
            gtk_widget_queue_draw(GTK_WIDGET(w));
        }
        if (frames > 0 && !drawn) drawn = now;
        if (drawn && now - drawn > SETTLE_MS * 1000) break;
        if (now - start > GIVE_UP_MS * 1000) break;
    }
    g_source_remove(awake);
    if (handler) g_signal_handler_disconnect(clock, handler);
    return drawn != 0;
}

static bool save_window(GtkWindow *w, const char *path)
{
    int width = gtk_widget_get_width(GTK_WIDGET(w)), height = gtk_widget_get_height(GTK_WIDGET(w));
    g_autoptr(GdkPaintable) paintable = gtk_widget_paintable_new(GTK_WIDGET(w));
    GtkSnapshot *snap = gtk_snapshot_new();
    gtk_snapshot_scale(snap, SCALE, SCALE);
    gdk_paintable_snapshot(paintable, snap, width, height);
    g_autoptr(GskRenderNode) node = gtk_snapshot_free_to_node(snap);
    GskRenderer *renderer = gtk_native_get_renderer(GTK_NATIVE(w));
    if (!node || !renderer) return false;
    graphene_rect_t viewport = GRAPHENE_RECT_INIT(0, 0, (float)width * SCALE, (float)height * SCALE);
    g_autoptr(GdkTexture) texture = gsk_renderer_render_texture(renderer, node, &viewport);
    return texture && gdk_texture_save_to_png(texture, path);
}

static bool render_window(GtkWindow *w, const char *dir, const char *name, const char *scheme)
{
    g_autofree char *file = g_strdup_printf("%s-%s.png", name, scheme);
    g_autofree char *path = g_build_filename(dir, file, NULL);
    bool ok = show_and_settle(w) && save_window(w, path);
    if (!ok) fprintf(stderr, "i3-mouse: could not render %s\n", path);
    gtk_window_destroy(w);
    return ok;
}

static bool write_png(cairo_surface_t *s, const char *dir, const char *file)
{
    g_autofree char *path = g_build_filename(dir, file, NULL);
    bool ok = cairo_surface_write_to_png(s, path) == CAIRO_STATUS_SUCCESS;
    if (!ok) fprintf(stderr, "i3-mouse: could not write %s\n", path);
    cairo_surface_destroy(s);
    return ok;
}

/* The cheat sheet of each mode, as the overlay draws it, on transparency. */
static bool render_cheat_sheets(const char *dir)
{
    static const char *const MODES[] = {"normal", "hint", "grid", "scroll"};
    const config *c = engine_config();
    bool ok = true;
    for (size_t i = 0; c && i < G_N_ELEMENTS(MODES); i++) {
        int mode = config_mode_index(c, MODES[i]), w, h;
        if (mode < 0) continue;
        draw_cheatsheet_size(c, mode, SCALE, &w, &h);
        cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
        cairo_t *cr = cairo_create(s);
        draw_cheatsheet(cr, c, mode, SCALE);
        cairo_destroy(cr);
        g_autofree char *file = g_strdup_printf("cheatsheet-%s-dark.png", MODES[i]);
        ok &= write_png(s, dir, file);
    }
    return ok;
}

static bool render_icon(const char *dir)
{
    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 512, 512);
    cairo_t *cr = cairo_create(s);
    draw_app_icon(cr, 512);
    cairo_destroy(cr);
    return write_png(s, dir, "icon.png");
}

int ui_render(const char *dir)
{
    if (!ui_app_for_render()) {
        fprintf(stderr, "i3-mouse: --render-ui needs a display (Xvfb will do)\n");
        return 1;
    }
    if (g_mkdir_with_parents(dir, 0755) != 0) {
        fprintf(stderr, "i3-mouse: can't create %s\n", dir);
        return 1;
    }
    /* a transition caught halfway would end up in the picture */
    g_object_set(gtk_settings_get_default(), "gtk-enable-animations", FALSE, NULL);
    model_refresh();
    icons_install();
    /* without a compositor GTK draws a frame to resize the window by; the
     * pictures show the window as a compositor would, without it */
    g_autoptr(GtkCssProvider) css = gtk_css_provider_new();
    gtk_css_provider_load_from_string(css, "window.solid-csd { margin: 0; padding: 0; box-shadow: none; }");
    gtk_style_context_add_provider_for_display(gdk_display_get_default(), GTK_STYLE_PROVIDER(css),
                                               GTK_STYLE_PROVIDER_PRIORITY_USER + 1);

    GtkApplication *app = ui_app();
    AdwStyleManager *style = adw_style_manager_get_default();
    static const struct { const char *name; AdwColorScheme scheme; } SCHEMES[] = {
        {"light", ADW_COLOR_SCHEME_FORCE_LIGHT}, {"dark", ADW_COLOR_SCHEME_FORCE_DARK},
    };
    bool ok = true;
    for (size_t s = 0; s < G_N_ELEMENTS(SCHEMES); s++) {
        adw_style_manager_set_color_scheme(style, SCHEMES[s].scheme);
        for (int p = 0; p < PANE_COUNT; p++) {
            GtkWindow *w = settings_window_new(app);
            settings_window_select(w, (settings_pane)p);
            g_autofree char *name = g_strdup_printf("settings-%s", model_pane_name((settings_pane)p));
            ok &= render_window(w, dir, name, SCHEMES[s].name);
        }
        ok &= render_window(help_window_new(app), dir, "help", SCHEMES[s].name);
        ok &= render_window(welcome_window_new(app), dir, "welcome", SCHEMES[s].name);
    }
    adw_style_manager_set_color_scheme(style, ADW_COLOR_SCHEME_DEFAULT);
    ok &= render_cheat_sheets(dir);
    ok &= render_icon(dir);
    printf("rendered into %s\n", dir);
    return ok ? 0 : 1;
}
