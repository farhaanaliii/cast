#include "toml.h"
#include "depfile.h"
#include "registry_internal.h"
#include "process.h"
#include "manifest.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

/* Fuzz harness for the parsers that eat untrusted files: TOML
 * (manifest, index, lockfile), compiler depfiles, version strings,
 * and Windows argument quoting.
 *
 * With clang -fsanitize=fuzzer this is a libFuzzer target. Built
 * plain it replays deterministic seeded mutations of the seed
 * corpus, which is what CI runs on Linux and Windows. Malformed
 * input must produce a plain error or a clean parse, never a crash.
 */

static void exercise_toml(const char *text) {
    TomlDoc doc;
    String err = string_create(NULL);
    if (toml_parse(text, &doc, &err)) {
        for (size_t i = 0; i < doc.sections.len; i++) {
            const TomlSection *sec = (const TomlSection *)array_get(&doc.sections, i);
            for (size_t j = 0; j < sec->pairs.len; j++) {
                const TomlPair *pair = (const TomlPair *)array_get(&sec->pairs, j);
                volatile long sink = pair->line + (long)pair->type;
                (void)sink;
            }
            Recipe recipe;
            String recipe_err = string_create(NULL);
            if (recipe_parse_section(sec, "fuzz", &recipe, &recipe_err)) {
                String validate_err = string_create(NULL);
                (void)recipe_validate_complete(&recipe, "fuzz", "[fuzz]", sec->line, &validate_err);
                string_free(&validate_err);
            }
            recipe_free(&recipe);
            string_free(&recipe_err);
        }
        toml_free(&doc);
    }
    string_free(&err);
}

static void exercise_depfile(const char *text) {
    Array deps = string_array_create();
    if (cast_depfile_parse_text(text, &deps)) {
        for (size_t i = 0; i < deps.len; i++) {
            const char *dep = (const char *)array_get(&deps, i);
            size_t len = strlen(dep);
            if (len == 0 || dep[len - 1] == ':') {
                fprintf(stderr, "fuzz invariant: bad dep `%s`\n", dep);
                abort();
            }
        }
    }
    string_array_free(&deps);
}

static void exercise_version(const char *a, const char *b) {
    int ab = cast_version_compare(a, b);
    int ba = cast_version_compare(b, a);
    if (ab == 2 || ba == 2) {
        if (ab != ba) {
            fprintf(stderr, "fuzz invariant: version unparseable asymmetry %d %d\n", ab, ba);
            abort();
        }
    } else if (ab != -ba) {
        fprintf(stderr, "fuzz invariant: version antisymmetry %d %d\n", ab, ba);
        abort();
    }
    String prefix = string_create(NULL);
    String version = string_create(NULL);
    if (cast_tag_version_parts(a, &prefix, &version)) {
        String joined = string_create(NULL);
        string_append_str(&joined, prefix.data);
        string_append_str(&joined, version.data);
        if (strcmp(joined.data, a) != 0) {
            fprintf(stderr, "fuzz invariant: tag parts do not reconstruct\n");
            abort();
        }
        string_free(&joined);
    }
    string_free(&prefix);
    string_free(&version);
}

static void exercise_quoting(const char *text) {
    Array args = string_array_create();
    string_array_push(&args, text);
    String formatted = process_format_cmd("prog", &args);
    if (formatted.len < 4) abort();
    string_free(&formatted);
    string_array_free(&args);
}

static void exercise(const uint8_t *data, size_t size) {
    if (size > 65536) size = 65536;
    char *text = malloc(size + 1);
    if (!text) return;
    memcpy(text, data, size);
    text[size] = '\0';
    /* Embedded NUL truncates: the parsers take C strings. */
    exercise_toml(text);
    exercise_depfile(text);
    exercise_version(text, "1.0.0");
    exercise_version("v2.1.0-beta.1+build", text);
    exercise_quoting(text);
    free(text);
}

#ifdef __clang__
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    exercise(data, size);
    return 0;
}
#endif

#ifndef CAST_FUZZ_LIBFUZZER
static const char *const seeds[] = {
    "[package]\nname = \"app\"\nversion = \"1.0.0\"\nlang = \"c\"\n",
    "[[versions]]\nversion = \"1.7.19\"\ntag = \"v1.7.19\"\n[versions.generate]\nfile = \"x.h\"\nlines = [\"#define X 1\"]\n",
    "[dependencies.curl]\nversion = \"8.24.0\"\nregistry = \"example\"\n[dependencies.curl.platforms.windows]\ndefines = [\"WIN32\"]\n",
    "C:\\proj\\main.o: C:\\proj\\src\\main.c \\\n C:\\proj\\include\\a.h\n",
    "main.o: src/my\\ file.c include/$$gen.h\ninclude/a.h:\n",
    "v1.0.0-beta.1+build.5",
    "refs/tags/v1.0.0^{commit}",
    "[build]\nflags = [\n\"-Wall\",\n\"-Wextra\",\n]\npkg_config = [\"gtk4|install hint\"]\n",
};

static uint64_t rng_state = 0x9e3779b97f4a7c15ULL;
static uint64_t rng_next(void) {
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 7;
    rng_state ^= rng_state << 17;
    return rng_state;
}

int main(int argc, char **argv) {
    long iterations = 200000;
    if (argc > 1) iterations = strtol(argv[1], NULL, 10);
    size_t seed_count = sizeof(seeds) / sizeof(seeds[0]);
    for (size_t i = 0; i < seed_count; i++) {
        exercise((const uint8_t *)seeds[i], strlen(seeds[i]));
    }
    for (long i = 0; i < iterations; i++) {
        const char *seed = seeds[rng_next() % seed_count];
        size_t len = strlen(seed);
        char *buf = malloc(len + 64);
        if (!buf) return 1;
        memcpy(buf, seed, len + 1);
        size_t mutations = 1 + (size_t)(rng_next() % 8);
        for (size_t m = 0; m < mutations; m++) {
            size_t pos = len > 0 ? (size_t)(rng_next() % len) : 0;
            switch (rng_next() % 4) {
                case 0:
                    if (len > 0) buf[pos] = (char)(rng_next() % 128);
                    break;
                case 1:
                    if (len > 1) {
                        memmove(buf + pos, buf + pos + 1, len - pos);
                        len--;
                    }
                    break;
                case 2: {
                    static const char insert_chars[] = "[]=\"#\\.:-+*?{' \n\t";
                    memmove(buf + pos + 1, buf + pos, len - pos + 1);
                    buf[pos] = insert_chars[rng_next() % (sizeof(insert_chars) - 1)];
                    len++;
                    break;
                }
                default:
                    if (len > 0) buf[pos] = buf[(size_t)(rng_next() % len)];
                    break;
            }
        }
        exercise((const uint8_t *)buf, len);
        free(buf);
    }
    printf("fuzz: %ld iterations, no crash\n", iterations);
    return 0;
}
#endif
