/* Updates on Linux: once a day the newest release on GitHub is compared with
 * this copy (src/update.c reads it), and Update installs it the way this copy
 * was installed: a git clone is pulled and built again, an RPM is replaced by
 * the new one through dnf, and anything else gets the release page. The tray
 * menu and Settings › About show the state; every change notifies through the
 * model. The C twin of src/macos/ui/Updater.swift. */
#ifndef I3M_UI_UPDATER_H
#define I3M_UI_UPDATER_H

#include <stdbool.h>

typedef enum {
    UPDATER_IDLE,               /* not checked since the start */
    UPDATER_CHECKING,
    UPDATER_CURRENT,            /* nothing newer */
    UPDATER_AVAILABLE,          /* version is newer than this copy */
    UPDATER_DOWNLOADING,
    UPDATER_INSTALLING,
    UPDATER_CHECK_FAILED,       /* error says why */
    UPDATER_FAILED,             /* the update failed (error says why); it can be tried again */
} updater_state;

typedef enum {
    UPDATER_BY_SOURCE,          /* built from a git clone: git pull and make install there */
    UPDATER_BY_PACKAGE,         /* the RPM: the release's RPM, signed, through pkexec dnf */
    UPDATER_BY_HAND,            /* anything else: the release page */
} updater_method;

typedef struct {
    updater_state  state;
    updater_method method;
    char version[32];           /* the newer version, once known */
    char page[512];             /* its release page */
    char error[512];
    char command[1024];         /* when only a terminal can finish the update: what to run there */
} updater_status;

const updater_status *updater(void);
void updater_start(void);       /* when the UI starts: the daily check */
void updater_check(void);       /* now, whatever the last check */
void updater_install(void);     /* the newer version, once one is known */
void updater_update_now(void);  /* i3-mouse --update: check, then install if newer */
bool updater_busy(void);        /* checking, downloading or installing */
bool updater_auto(void);        /* checks once a day; on by default */
void updater_set_auto(bool on);
/* For Settings › About: "i3-mouse is up to date.", "Version 0.3.2 is available."... */
const char *updater_status_line(void);

#endif
