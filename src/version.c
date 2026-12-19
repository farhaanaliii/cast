#include "registry_internal.h"
#include "fs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdint.h>

/* Version comparison: numeric dotted core after stripping a leading
 * v, pre-release suffix sorts before the release, build metadata is
 * ignored. Anything else is unparseable and never auto-moves. */
typedef struct {
    bool parseable;
    long core[16];
    size_t core_len;
    String prerelease;
} Version;

static bool parse_version(const char *text, Version *out) {
    out->parseable = false;
    out->core_len = 0;
    out->prerelease = string_create(NULL);
    if (!text || text[0] == 0) return false;
    const char *p = text;
    if (*p == 'v' || *p == 'V') p++;
    if (!isdigit((unsigned char)*p)) return false;
    while (true) {
        if (!isdigit((unsigned char)*p)) return false;
        long value = 0;
        while (isdigit((unsigned char)*p)) {
            value = value * 10 + (*p - '0');
            if (value > 1000000000L) return false;
            p++;
        }
        if (out->core_len >= 16) return false;
        out->core[out->core_len++] = value;
        if (*p == '.') {
            p++;
            continue;
        }
        break;
    }
    if (*p == '-') {
        p++;
        if (*p == 0) return false;
        const char *start = p;
        while (*p && *p != '+') {
            if (!isalnum((unsigned char)*p) && *p != '-' && *p != '.') return false;
            p++;
        }
        if (p == start || p[-1] == '.') return false;
        for (const char *q = start; q < p; q++) string_append_char(&out->prerelease, *q);
        if (strstr(out->prerelease.data, "..")) return false;
    }
    if (*p == '+') {
        p++;
        if (*p == 0 || *p == '.') return false;
        const char *start = p;
        while (*p) {
            if (!isalnum((unsigned char)*p) && *p != '-' && *p != '.') return false;
            p++;
        }
        if (p[-1] == '.') return false;
        String meta = string_create(NULL);
        for (const char *q = start; q < p; q++) string_append_char(&meta, *q);
        bool bad = strstr(meta.data, "..") != NULL;
        string_free(&meta);
        if (bad) return false;
    }
    if (*p != 0) return false;
    out->parseable = true;
    return true;
}

static int compare_prerelease(const char *a, const char *b) {
    if (a[0] == 0 && b[0] == 0) return 0;
    if (a[0] == 0) return 1;
    if (b[0] == 0) return -1;
    const char *pa = a;
    const char *pb = b;
    while (true) {
        const char *ea = strchr(pa, '.');
        const char *eb = strchr(pb, '.');
        size_t la = ea ? (size_t)(ea - pa) : strlen(pa);
        size_t lb = eb ? (size_t)(eb - pb) : strlen(pb);
        bool na = la > 0;
        bool nb = lb > 0;
        for (size_t i = 0; i < la; i++)
            if (!isdigit((unsigned char)pa[i])) na = false;
        for (size_t i = 0; i < lb; i++)
            if (!isdigit((unsigned char)pb[i])) nb = false;
        if (na && nb) {
            /* Compare as big integers: strip leading zeros, longer
             * wins, then lexicographic. strtol would saturate. */
            const char *sa = pa;
            const char *sb = pb;
            size_t na_len = la;
            size_t nb_len = lb;
            while (na_len > 1 && *sa == '0') {
                sa++;
                na_len--;
            }
            while (nb_len > 1 && *sb == '0') {
                sb++;
                nb_len--;
            }
            if (na_len != nb_len) return na_len < nb_len ? -1 : 1;
            int cmp = strncmp(sa, sb, na_len);
            if (cmp != 0) return cmp < 0 ? -1 : 1;
        } else if (na != nb) {
            return na ? -1 : 1;
        } else {
            size_t min = la < lb ? la : lb;
            int cmp = strncmp(pa, pb, min);
            if (cmp != 0) return cmp < 0 ? -1 : 1;
            if (la != lb) return la < lb ? -1 : 1;
        }
        if (!ea && !eb) return 0;
        if (!ea) return -1;
        if (!eb) return 1;
        pa = ea + 1;
        pb = eb + 1;
    }
}

/* Returns -1, 0, 1, or 2 when either side is unparseable. */
int cast_version_compare(const char *a, const char *b) {
    Version va;
    Version vb;
    bool oka = parse_version(a, &va);
    bool okb = parse_version(b, &vb);
    if (!oka || !okb) {
        string_free(&va.prerelease);
        string_free(&vb.prerelease);
        return 2;
    }
    size_t len = va.core_len > vb.core_len ? va.core_len : vb.core_len;
    int result = 0;
    for (size_t i = 0; i < len; i++) {
        long ca = i < va.core_len ? va.core[i] : 0;
        long cb = i < vb.core_len ? vb.core[i] : 0;
        if (ca != cb) {
            result = ca < cb ? -1 : 1;
            break;
        }
    }
    if (result == 0) result = compare_prerelease(va.prerelease.data, vb.prerelease.data);
    string_free(&va.prerelease);
    string_free(&vb.prerelease);
    return result;
}

bool cast_version_parseable(const char *text) {
    Version v;
    bool ok = parse_version(text, &v);
    string_free(&v.prerelease);
    return ok;
}

/* Split a tag into prefix and version, for example "v" and "1.7.18".
 * The version starts at the first digit. */
bool cast_tag_version_parts(const char *tag, String *out_prefix, String *out_version) {
    string_clear(out_prefix);
    string_clear(out_version);
    const char *p = tag;
    while (*p && !isdigit((unsigned char)*p)) p++;
    if (*p == 0) return false;
    for (const char *q = tag; q < p; q++) string_append_char(out_prefix, *q);
    string_append_str(out_version, p);
    return cast_version_parseable(out_version->data);
}
