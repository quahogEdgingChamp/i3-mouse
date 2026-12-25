/* i3-mouse: drive the mouse from the keyboard, the i3 way. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "engine.h"
#include "platform.h"
#include "version.h"

#ifdef __APPLE__
void ui_render(const char *dir);   /* src/macos/ui */
void ui_doctor(void);
void ui_uninstall(void);
int  ui_update_remote(void);       /* 0: the running copy was asked to update */
#endif
#ifdef __linux__
#include "linux/app.h"
#endif
#ifdef _WIN32
#include "windows/app.h"
#endif
#if defined __linux__ || defined _WIN32
#define REMOTE 1                   /* the copy that runs takes commands */
#endif

static bool keys_only;

static const char *mods_text(unsigned m)
{
    static char buf[64];
    buf[0] = 0;
    if (m & MOD_SUPER) strcat(buf, "Super+");
    if (m & MOD_CTRL)  strcat(buf, "Ctrl+");
    if (m & MOD_ALT)   strcat(buf, "Alt+");
    if (m & MOD_SHIFT) strcat(buf, "Shift+");
    return buf;
}

bool input_key(keyid key, unsigned mods, bool down, bool repeat, int native)
{
    if (keys_only) {
        if (!repeat)
            printf("%-4s %s%-12s native=%d\n", down ? "down" : "up",
                   key_is_modifier(key) ? "" : mods_text(mods),
                   key == KEY_NONE ? "(unmapped)" : key_name(key), native);
        fflush(stdout);
        return false;
    }
    bool swallow = engine_key(key, mods, down, repeat);
    return swallow;
}

static void usage(FILE *f)
{
    fprintf(f,
        "usage: i3-mouse [-c FILE] [-v]   run (press $mod+m to start moving)\n"
        "       i3-mouse --check [-c FILE] check the config and list the modes\n"
        "       i3-mouse --keys            print the keys you press (Ctrl+C to stop)\n"
        "       i3-mouse --print-config    print the built-in config\n"
        "       i3-mouse --selftest        move the cursor through every mode and check it\n"
#ifdef __APPLE__
        "       i3-mouse --doctor          print what the app sees: permission, Secure Input, config\n"
        "       i3-mouse --render-ui DIR   save the windows as PNG files into DIR\n"
        "       i3-mouse --uninstall       remove the login item and the permission entry\n"
        "       i3-mouse --update          tell the copy that runs to install a newer version, if any\n"
#endif
#ifdef __linux__
        "       i3-mouse --doctor          print what the app sees: session, display, grabs, config\n"
        "       i3-mouse --render-ui DIR   save the windows as PNG files into DIR\n"
        "\n"
        "To the copy that runs:\n"
        "       i3-mouse --mode NAME       enter a mode (default leaves it), e.g. from an i3 bindsym\n"
#endif
#ifdef _WIN32
        "       i3-mouse --doctor          print what the app sees: rights, displays, the hook, config\n"
        "       i3-mouse --render-ui DIR   save the windows as PNG files into DIR\n"
        "       i3-mouse --install         copy it to your Programs folder, with a Start menu entry\n"
        "       i3-mouse --uninstall       remove that copy and its entries; your config stays\n"
        "\n"
        "To the copy that runs:\n"
        "       i3-mouse --mode NAME       enter a mode (default leaves it), e.g. from a script\n"
#endif
#ifdef REMOTE
        "       i3-mouse --show WHAT       open settings, help or welcome, or toggle the cheatsheet\n"
        "       i3-mouse --pause | --resume | --quit\n"
        "       i3-mouse --update          install a newer version, if there is one\n"
#endif
        "\n"
        "Config: $I3MOUSE_CONFIG, $XDG_CONFIG_HOME/i3-mouse/config or\n"
        "~/.config/i3-mouse/config; otherwise the built-in one.\n");
}

static int check(void)
{
    const config *c = engine_config();
    const char *p = engine_config_path();
    printf("config ok: %s\n", p[0] ? p : "built-in");
    for (int m = 0; m < c->nmodes; m++) {
        int n = 0;
        for (int i = 0; i < c->nbinds; i++) n += c->binds[i].mode == m;
        printf("  mode %-10s %3d bindings\n", c->modes[m], n);
    }
    for (int i = 0; i < c->nmodtaps; i++)
        printf("  modtap %s acts as %s\n", key_name(c->modtaps[i].mod), key_name(c->modtaps[i].as));
    return 0;
}

int main(int argc, char **argv)
{
    const char *config_path = NULL, *render_dir = NULL;
    bool verbose = false, do_check = false, doctor = false;
#ifdef REMOTE
    const char *remote = NULL, *remote_arg = NULL;
#endif
#ifdef _WIN32
    app_console();
#endif
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if ((!strcmp(a, "-c") || !strcmp(a, "--config")) && i + 1 < argc) config_path = argv[++i];
        else if (!strcmp(a, "-v") || !strcmp(a, "--verbose")) verbose = true;
        else if (!strcmp(a, "--keys")) keys_only = true;
        else if (!strcmp(a, "--check")) do_check = true;
        else if (!strcmp(a, "--selftest")) app_selftest = true;
#ifdef __APPLE__
        else if (!strcmp(a, "--doctor")) doctor = true;
        else if (!strcmp(a, "--uninstall")) { ui_uninstall(); return 0; }
        else if (!strcmp(a, "--update")) {
            if (ui_update_remote() == 0) return 0;
            fprintf(stderr, "i3-mouse is not running\n");
            return 1;
        }
        else if (!strcmp(a, "--render-ui") && i + 1 < argc) render_dir = argv[++i];
#endif
#ifdef _WIN32
        else if (!strcmp(a, "--after") && i + 1 < argc) ui_wait_for(argv[++i]);
        else if (!strcmp(a, "--install")) return ui_install();
        else if (!strcmp(a, "--uninstall")) return ui_uninstall();
#endif
#ifdef REMOTE
        else if (!strcmp(a, "--doctor")) doctor = true;
        else if (!strcmp(a, "--render-ui") && i + 1 < argc) render_dir = argv[++i];
        else if (!strcmp(a, "--mode") && i + 1 < argc) { remote = "mode"; remote_arg = argv[++i]; }
        else if (!strcmp(a, "--show") && i + 1 < argc) { remote = "show"; remote_arg = argv[++i]; }
        else if (!strcmp(a, "--pause")) remote = "pause";
        else if (!strcmp(a, "--resume")) remote = "resume";
        else if (!strcmp(a, "--quit")) remote = "quit";
        else if (!strcmp(a, "--update")) remote = "update";
#endif
        else if (!strcmp(a, "--print-config")) { fputs(config_default_text(), stdout); return 0; }
        else if (!strcmp(a, "--version")) { puts("i3-mouse " I3M_VERSION); return 0; }
        else if (!strcmp(a, "-h") || !strcmp(a, "--help")) { usage(stdout); return 0; }
        else { usage(stderr); return 2; }
    }
#ifdef REMOTE
    if (remote) {
        int r = ui_remote(remote, remote_arg);
        if (r == 0) return 0;
        if (r == 2) {
            fprintf(stderr, "i3-mouse runs as administrator; run this command as administrator too\n");
            return 1;
        }
        if (strcmp(remote, "show")) {
            fprintf(stderr, "i3-mouse is not running\n");
            return 1;
        }
        ui_show_on_start(remote_arg);   /* start it, then show that */
    }
#endif
    if (keys_only) {
        fprintf(stderr, "Press keys; Ctrl+C to stop. Hold J, K, L to see which modifier your board sends.\n");
        return plat_main(true);
    }

    char err[512];
    if (!engine_init(config_path, verbose, err, sizeof err)) {
        const char *p = engine_config_path();
        fprintf(stderr, "i3-mouse: %s: %s\n", p[0] ? p : "built-in config", err);
        if (do_check) return 1;
        /* keep running on the built-in config; the menu shows the error */
        fprintf(stderr, "i3-mouse: using the built-in config until the file is fixed\n");
    }
    if (do_check) return check();
#ifdef __APPLE__
    if (doctor) { ui_doctor(); return 0; }
    if (render_dir) { ui_render(render_dir); return 0; }
#elif defined REMOTE
    if (doctor) return app_doctor();
    if (render_dir) return ui_render(render_dir);
#else
    (void)doctor; (void)render_dir;
#endif
#ifdef _WIN32
    app_log_to_terminal = verbose;
#endif
    if (verbose) fprintf(stderr, "i3-mouse: config %s\n", engine_config_path()[0] ? engine_config_path() : "built-in");
    return plat_main(false);
}
