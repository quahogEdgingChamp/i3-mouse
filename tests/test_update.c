/* Version numbers and release documents (src/update.c). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/update.h"

static int failures, checks;
#define CHECK(cond) do { checks++; if (!(cond)) { failures++; \
    fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); } } while (0)

static void test_compare(void)
{
    CHECK(update_compare("0.3.10", "0.3.9") > 0);
    CHECK(update_compare("0.3.9", "0.3.10") < 0);
    CHECK(update_compare("v0.3.1", "0.3.1") == 0);
    CHECK(update_compare("1.0", "1.0.0") == 0);
    CHECK(update_compare("0.4", "0.3.99") > 0);
    CHECK(update_compare("1.2.3", "1.2.3.1") < 0);
    CHECK(update_compare("10.0.0", "9.9.9") > 0);
    /* not digits and dots: below every real version, equal to each other */
    CHECK(update_compare("nightly", "0.0.1") < 0);
    CHECK(update_compare("0.0.1", "1.0-beta") > 0);
    CHECK(update_compare("1..2", "0.1") < 0);
    CHECK(update_compare("1.", "0.1") < 0);
    CHECK(update_compare("", "x") == 0);
}

/* The shape of GitHub's answer: nested objects with keys of the same names,
 * release notes full of quotes and braces, assets with uploaders. */
static const char *RELEASE =
    "{\"url\":\"https://api.github.com/repos/o/r/releases/1\","
    "\"html_url\":\"https://github.com/o/r/releases/tag/v0.3.1\",\"id\":1,"
    "\"author\":{\"login\":\"x\",\"html_url\":\"https://github.com/x\",\"site_admin\":false},"
    "\"tag_name\":\"v0.3.1\",\"name\":\"i3-mouse 0.3.1\",\"draft\":false,\"immutable\":false,"
    "\"prerelease\":false,\"assets\":["
    "{\"id\":2,\"name\":\"i3-mouse-0.3.1-1.fc44.x86_64.rpm\",\"label\":null,"
    "\"uploader\":{\"login\":\"x\",\"html_url\":\"https://github.com/x\",\"name\":\"not an asset\"},"
    "\"size\":123456,\"digest\":\"sha256:ab\",\"download_count\":0,"
    "\"browser_download_url\":\"https://github.com/o/r/releases/download/v0.3.1/i3-mouse-0.3.1-1.fc44.x86_64.rpm\"},"
    "{\"id\":3,\"name\":\"i3-mouse-0.3.1.dmg\",\"size\":-1.5e3,"
    "\"browser_download_url\":\"https:\\/\\/github.com\\/o\\/r\\/releases\\/download\\/v0.3.1\\/i3-mouse-0.3.1.dmg\"}"
    "],\"tarball_url\":null,"
    "\"body\":\"Fixed: \\\"y\\\" and {n} [scroll] \\u00e9\\n\\\\ done\"}";

static void test_parse(void)
{
    update_release r;
    CHECK(update_parse(RELEASE, &r));
    CHECK(!strcmp(r.version, "0.3.1"));
    CHECK(!strcmp(r.page, "https://github.com/o/r/releases/tag/v0.3.1"));   /* not the author's */
    CHECK(r.nassets == 2);
    const update_asset *dmg = update_asset_named(&r, "i3-mouse-0.3.1.dmg");
    CHECK(dmg && !strcmp(dmg->url, "https://github.com/o/r/releases/download/v0.3.1/i3-mouse-0.3.1.dmg"));
    const update_asset *rpm = update_asset_named(&r, "i3-mouse-0.3.1-1.fc44.x86_64.rpm");
    CHECK(rpm && strstr(rpm->url, "/v0.3.1/i3-mouse-0.3.1-1.fc44.x86_64.rpm"));
    CHECK(!update_asset_named(&r, "not an asset"));
    CHECK(!update_asset_named(&r, "i3-mouse-0.3.1"));

    /* pretty-printed, as curl shows it */
    const char *pretty = "\n{\n  \"tag_name\" : \"v1.2\",\r\n\t\"assets\": [ ],\n  \"html_url\": \"p\"\n}\n";
    CHECK(update_parse(pretty, &r));
    CHECK(!strcmp(r.version, "1.2") && r.nassets == 0 && !strcmp(r.page, "p"));

    /* escapes are decoded in the fields kept */
    CHECK(update_parse("{\"tag_name\":\"0.1\",\"assets\":[{\"name\":\"caf\\u00e9 \\\"x\\\"\","
                       "\"browser_download_url\":\"u\"}]}", &r));
    CHECK(r.nassets == 1 && !strcmp(r.assets[0].name, "caf\xc3\xa9 \"x\""));
}

static void test_refused(void)
{
    update_release r;
    CHECK(!update_parse(NULL, &r));
    CHECK(!update_parse("", &r));
    CHECK(!update_parse("[]", &r));
    CHECK(!update_parse("{\"message\":\"API rate limit exceeded\"}", &r));   /* GitHub's 403 */
    CHECK(!update_parse("{\"tag_name\":\"nightly\"}", &r));
    CHECK(!update_parse("{\"tag_name\":\"v0.3.1\",\"draft\":true}", &r));
    CHECK(!update_parse("{\"tag_name\":\"v0.3.1\",\"prerelease\":true}", &r));
    CHECK(!update_parse("{\"tag_name\":\"v0.3.1\"} trailing", &r));
    CHECK(!update_parse("{\"tag_name\":\"v0.3.1\",", &r));
    CHECK(!update_parse("{\"tag_name\":\"v0.3.1", &r));
    CHECK(!update_parse("{\"tag_name\":\"v0.3.1\",\"x\":\"\\", &r));
    CHECK(!update_parse("{\"tag_name\":\"v0.3.1\",\"x\":\"\\u12\"}", &r));
    CHECK(!update_parse("{\"tag_name\":\"v0.3.1\",\"x\":\"a\\u0000b\"}", &r));
    CHECK(!update_parse("{\"tag_name\":\"v0.3.1\",\"x\":\"a\nb\"}", &r));    /* raw control character */
    CHECK(!update_parse("{\"tag_name\":\"v0.3.1\" \"x\":1}", &r));
    CHECK(!update_parse("{\"tag_name\":\"v0.3.1\",\"x\":tru}", &r));
    CHECK(r.version[0] == 0 && r.nassets == 0);   /* nothing half-read is left behind */

    /* nesting: refused when too deep, never recursed into without bound */
    char deep[4096];
    int n = snprintf(deep, sizeof deep, "{\"tag_name\":\"v1\",\"x\":");
    for (int i = 0; i < 1000; i++) deep[n++] = '[';
    deep[n] = 0;
    CHECK(!update_parse(deep, &r));
    n = snprintf(deep, sizeof deep, "{\"tag_name\":\"v1\",\"x\":");
    for (int i = 0; i < 20; i++) deep[n++] = '[';
    for (int i = 0; i < 20; i++) deep[n++] = ']';
    snprintf(deep + n, sizeof deep - (size_t)n, "}");
    CHECK(update_parse(deep, &r));

    /* a field too long to keep is dropped, not cut: no asset with a cut address */
    char longurl[2048];
    n = snprintf(longurl, sizeof longurl, "{\"tag_name\":\"1\",\"assets\":[{\"name\":\"a\",\"browser_download_url\":\"");
    for (int i = 0; i < 600; i++) longurl[n++] = 'u';
    snprintf(longurl + n, sizeof longurl - (size_t)n, "\"}]}");
    CHECK(update_parse(longurl, &r));
    CHECK(r.nassets == 0);
    char longtag[256];
    n = snprintf(longtag, sizeof longtag, "{\"tag_name\":\"");
    for (int i = 0; i < 60; i++) longtag[n++] = '1';
    snprintf(longtag + n, sizeof longtag - (size_t)n, "\"}");
    CHECK(!update_parse(longtag, &r));
}

/* A document from a file, e.g. a real answer saved with curl: the test prints
 * what it read. */
static void parse_file(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); failures++; return; }
    static char buf[1 << 20];
    size_t n = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[n] = 0;
    update_release r;
    bool ok = update_parse(buf, &r);
    printf("%s: %s, version %s, page %s\n", path, ok ? "read" : "REFUSED", r.version, r.page);
    for (int i = 0; i < r.nassets; i++) printf("  %s\n    %s\n", r.assets[i].name, r.assets[i].url);
    CHECK(ok);
}

int main(int argc, char **argv)
{
    if (argc > 1) {
        for (int i = 1; i < argc; i++) parse_file(argv[i]);
        return failures != 0;
    }
    test_compare();
    test_parse();
    test_refused();
    printf("%d checks, %d failed\n", checks, failures);
    return failures != 0;
}
