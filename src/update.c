/* Release documents and version numbers: see update.h. */
#include "update.h"

#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define MAX_DEPTH 32    /* deeper JSON than this is refused, not recursed into */

/* ---------------------------------------------------------------- versions */

static bool plain_version(const char *v)
{
    if (*v == 'v') v++;
    if (!isdigit((unsigned char)*v)) return false;
    for (; *v; v++)
        if (!isdigit((unsigned char)*v) && !(*v == '.' && isdigit((unsigned char)v[1]))) return false;
    return true;
}

int update_compare(const char *a, const char *b)
{
    bool va = plain_version(a), vb = plain_version(b);
    if (!va || !vb) return va - vb;
    if (*a == 'v') a++;
    if (*b == 'v') b++;
    while (*a || *b) {
        unsigned long x = 0, y = 0;
        for (; isdigit((unsigned char)*a); a++) x = x * 10 + (unsigned long)(*a - '0');
        for (; isdigit((unsigned char)*b); b++) y = y * 10 + (unsigned long)(*b - '0');
        if (x != y) return x < y ? -1 : 1;
        if (*a == '.') a++;
        if (*b == '.') b++;
    }
    return 0;
}

/* ---------------------------------------------------------------- JSON */

typedef struct {
    const char *p;
    int depth;
} reader;

static void blank(reader *r)
{
    while (*r->p == ' ' || *r->p == '\t' || *r->p == '\n' || *r->p == '\r') r->p++;
}

static int hex(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* A string at r->p, decoded into out when out is given. *fits is false when
 * it is longer than len - 1. False when it isn't a well-formed string. */
static bool string(reader *r, char *out, size_t len, bool *fits)
{
    if (*r->p != '"') return false;
    r->p++;
    size_t n = 0;
    if (fits) *fits = true;
    for (;;) {
        unsigned char c = (unsigned char)*r->p++;
        uint32_t u = c;
        if (c == '"') break;
        if (c < 0x20) return false;          /* also the end of the text */
        if (c == '\\') {
            char e = *r->p++;
            switch (e) {
            case '"': case '\\': case '/': u = (uint32_t)e; break;
            case 'b': u = '\b'; break;
            case 'f': u = '\f'; break;
            case 'n': u = '\n'; break;
            case 'r': u = '\r'; break;
            case 't': u = '\t'; break;
            case 'u':
                u = 0;
                for (int i = 0; i < 4; i++) {
                    int h = hex(*r->p++);
                    if (h < 0) return false;
                    u = u * 16 + (uint32_t)h;
                }
                if (u == 0) return false;
                break;
            default: return false;
            }
        }
        if (!out) continue;
        /* \u escapes as UTF-8 (lone surrogates come out as they are: these
         * fields are names and addresses, compared byte for byte) */
        char b[3];
        size_t k = 0;
        if (c == '\\' && u >= 0x80) {
            if (u < 0x800) { b[k++] = (char)(0xc0 | u >> 6); }
            else { b[k++] = (char)(0xe0 | u >> 12); b[k++] = (char)(0x80 | (u >> 6 & 0x3f)); }
            b[k++] = (char)(0x80 | (u & 0x3f));
        } else {
            b[k++] = (char)u;
        }
        if (n + k >= len) {
            if (fits) *fits = false;
            continue;
        }
        memcpy(out + n, b, k);
        n += k;
    }
    if (out && len) out[n < len ? n : len - 1] = 0;
    return true;
}

static bool value(reader *r);

/* Calls each(key) for every member of the object at r->p; each reads the
 * value. */
static bool object(reader *r, bool (*each)(reader *, const char *, void *), void *data)
{
    if (*r->p != '{' || ++r->depth > MAX_DEPTH) return false;
    r->p++;
    blank(r);
    if (*r->p == '}') {
        r->p++;
        r->depth--;
        return true;
    }
    for (;;) {
        char key[32];
        bool fits;
        blank(r);
        if (!string(r, key, sizeof key, &fits)) return false;
        if (!fits) key[0] = 0;              /* no key we want is that long */
        blank(r);
        if (*r->p++ != ':') return false;
        blank(r);
        if (!each(r, key, data)) return false;
        blank(r);
        if (*r->p == ',') { r->p++; continue; }
        if (*r->p++ != '}') return false;
        r->depth--;
        return true;
    }
}

static bool skip_member(reader *r, const char *key, void *data)
{
    (void)key; (void)data;
    return value(r);
}

static bool array(reader *r, bool (*each)(reader *, void *), void *data)
{
    if (*r->p != '[' || ++r->depth > MAX_DEPTH) return false;
    r->p++;
    blank(r);
    if (*r->p == ']') {
        r->p++;
        r->depth--;
        return true;
    }
    for (;;) {
        blank(r);
        if (!each(r, data)) return false;
        blank(r);
        if (*r->p == ',') { r->p++; continue; }
        if (*r->p++ != ']') return false;
        r->depth--;
        return true;
    }
}

static bool skip_item(reader *r, void *data)
{
    (void)data;
    return value(r);
}

static bool literal(reader *r, const char *word)
{
    size_t n = strlen(word);
    if (strncmp(r->p, word, n)) return false;
    r->p += n;
    return true;
}

static bool number(reader *r)
{
    const char *start = r->p;
    if (*r->p == '-') r->p++;
    while (isdigit((unsigned char)*r->p) || *r->p == '.' || *r->p == 'e' || *r->p == 'E' || *r->p == '+' ||
           *r->p == '-')
        r->p++;
    return r->p > start;
}

/* Any value, read and forgotten. */
static bool value(reader *r)
{
    switch (*r->p) {
    case '"': return string(r, NULL, 0, NULL);
    case '{': return object(r, skip_member, NULL);
    case '[': return array(r, skip_item, NULL);
    case 't': return literal(r, "true");
    case 'f': return literal(r, "false");
    case 'n': return literal(r, "null");
    default: return number(r);
    }
}

/* ---------------------------------------------------------------- releases */

typedef struct {
    update_release *rel;
    bool unfinished;            /* a draft or a prerelease */
    bool have_tag;
} parse_state;

static bool asset_member(reader *r, const char *key, void *data)
{
    update_asset *a = data;
    bool fits = true;
    if (!strcmp(key, "name") && *r->p == '"') {
        if (!string(r, a->name, sizeof a->name, &fits)) return false;
        if (!fits) a->name[0] = 0;
        return true;
    }
    if (!strcmp(key, "browser_download_url") && *r->p == '"') {
        if (!string(r, a->url, sizeof a->url, &fits)) return false;
        if (!fits) a->url[0] = 0;
        return true;
    }
    return value(r);
}

static bool asset_item(reader *r, void *data)
{
    update_release *rel = data;
    update_asset a = {0};
    if (*r->p != '{') return value(r);
    if (!object(r, asset_member, &a)) return false;
    if (a.name[0] && a.url[0] && rel->nassets < UPDATE_MAX_ASSETS) rel->assets[rel->nassets++] = a;
    return true;
}

static bool release_member(reader *r, const char *key, void *data)
{
    parse_state *s = data;
    update_release *rel = s->rel;
    bool fits = true;
    if (!strcmp(key, "tag_name") && *r->p == '"') {
        if (!string(r, rel->version, sizeof rel->version, &fits)) return false;
        s->have_tag = fits && plain_version(rel->version);
        if (s->have_tag && rel->version[0] == 'v') memmove(rel->version, rel->version + 1, strlen(rel->version));
        return true;
    }
    if (!strcmp(key, "html_url") && *r->p == '"') {
        if (!string(r, rel->page, sizeof rel->page, &fits)) return false;
        if (!fits) rel->page[0] = 0;
        return true;
    }
    if (!strcmp(key, "assets") && *r->p == '[') return array(r, asset_item, rel);
    if ((!strcmp(key, "draft") || !strcmp(key, "prerelease")) && *r->p == 't') {
        s->unfinished = true;
        return value(r);
    }
    return value(r);
}

bool update_parse(const char *json, update_release *out)
{
    memset(out, 0, sizeof *out);
    if (!json) return false;
    parse_state s = {.rel = out};
    reader r = {.p = json};
    blank(&r);
    bool ok = object(&r, release_member, &s) && s.have_tag && !s.unfinished;
    if (ok) {
        blank(&r);
        ok = *r.p == 0;
    }
    if (!ok) memset(out, 0, sizeof *out);
    return ok;
}

const update_asset *update_asset_named(const update_release *r, const char *name)
{
    for (int i = 0; i < r->nassets; i++)
        if (!strcmp(r->assets[i].name, name)) return &r->assets[i];
    return NULL;
}
