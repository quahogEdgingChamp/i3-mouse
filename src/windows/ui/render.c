/* i3-mouse --render-ui DIR: draws every window into PNG files, light and dark,
 * for checking a layout without clicking through the app and for the pictures in
 * docs/. The names are those of the other two systems. */
#include "ui.h"

#include <objbase.h>
#include <stdio.h>
#include <string.h>

#include "../../linux/describe.h"

#define SCALE 2

static const char *folder;
static bool all_good = true;

static const char *path_of(const char *name, const char *look)
{
    static char path[1200];
    snprintf(path, sizeof path, "%s\\%s%s%s.png", folder, name, look[0] ? "-" : "", look);
    return path;
}

static void window(view *v, const char *name, bool dark)
{
    const char *path = path_of(name, dark ? "dark" : "light");
    if (v && view_render(v, SCALE, dark, path)) return;
    fprintf(stderr, "i3-mouse: could not render %s\n", path);
    all_good = false;
}

static void save(canvas *c, const char *path)
{
    wchar_t w[1200];
    if (!canvas_save_png(c, view_wide(path, w, 1200))) {
        fprintf(stderr, "i3-mouse: could not write %s\n", path);
        all_good = false;
    }
    canvas_close(c);
}

/* What the overlay draws, on transparency. */
static void drawings(void)
{
    static const char *const MODES[] = {"normal", "hint", "grid", "scroll"};
    const config *c = app_config();
    canvas cv;
    for (int i = 0; i < 4; i++) {
        char name[64];
        int mode = config_mode_index(c, MODES[i]), w, h;
        if (mode < 0) continue;
        draw_cheatsheet_size(c, mode, SCALE, &w, &h);
        if (!canvas_open(&cv, w, h)) continue;
        draw_cheatsheet(cv.g, c, mode, SCALE);
        snprintf(name, sizeof name, "cheatsheet-%s", MODES[i]);
        save(&cv, path_of(name, "dark"));
    }
    if (canvas_open(&cv, 512, 512)) {
        draw_app_icon(cv.g, 0, 0, 512, 100);
        save(&cv, path_of("icon", ""));
    }
    if (canvas_open(&cv, 5 * 64, 64)) {
        for (int k = GLYPH_IDLE; k <= GLYPH_PROBLEM; k++) draw_glyph(cv.g, k * 64 + 8, 8, 48, (draw_glyph_kind)k, 0x808890ff);
        save(&cv, path_of("tray", ""));
    }
}

int ui_render(const char *dir)
{
    wchar_t w[1200];
    char name[64];
    folder = dir;
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    CreateDirectoryW(view_wide(dir, w, 1200), NULL);
    model_refresh();
    for (int dark = 0; dark < 2; dark++) {
        for (int p = 0; p < PANE_COUNT; p++) {
            snprintf(name, sizeof name, "settings-%s", model_pane_name((settings_pane)p));
            window(settings_view((settings_pane)p), name, dark);
        }
        for (int i = 0; i < help_topics(); i++) {
            snprintf(name, sizeof name, i ? "help-%s" : "help", help_topic_name(i));
            window(help_view(help_topic_name(i)), name, dark);
        }
        window(welcome_view(), "welcome", dark);
    }
    drawings();
    printf("rendered into %s\n", dir);
    return all_good ? 0 : 1;
}
