/* What a release says about a newer version, for the in-app updaters of both
 * systems: comparing versions, and reading the document GitHub's
 * GET /repos/OWNER/REPO/releases/latest returns. Portable C with no JSON
 * library: the document is walked as JSON, and only the few fields an update
 * needs are kept. */
#ifndef I3M_UPDATE_H
#define I3M_UPDATE_H

#include <stdbool.h>
#include <stddef.h>

#define UPDATE_MAX_ASSETS 24

typedef struct {
    char name[128];             /* "i3-mouse-0.3.1.dmg" */
    char url[512];              /* browser_download_url */
} update_asset;

typedef struct {
    char         version[32];   /* tag_name without its "v": "0.3.1" */
    char         page[512];     /* html_url, the release's web page */
    int          nassets;
    update_asset assets[UPDATE_MAX_ASSETS];
} update_release;

/* Compares dotted version numbers ("0.3.10" > "0.3.9"); a leading "v" is
 * ignored and missing parts count as 0. <0, 0 or >0 like strcmp. A version
 * that isn't digits and dots sorts below every real one. */
int update_compare(const char *a, const char *b);

/* Reads a release document. False when it isn't one: not JSON, no tag_name
 * of digits and dots, or a draft or prerelease. Fields too long to keep are
 * dropped, never cut. */
bool update_parse(const char *json, update_release *out);

/* The asset named exactly so, or NULL. */
const update_asset *update_asset_named(const update_release *r, const char *name);

#endif
