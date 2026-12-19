#include "builder_internal.h"
#include "depfile.h"
#include "fs.h"
#include <stdint.h>
#include <string.h>

static uint64_t fingerprint_hash(uint64_t hash, const char *text) {
    const unsigned char *p = (const unsigned char *)text;
    while (*p) {
        hash ^= (uint64_t)*p++;
        hash *= 1099511628211ULL;
    }
    hash ^= 0xffULL;
    hash *= 1099511628211ULL;
    return hash;
}

static uint64_t fingerprint_hash_array(uint64_t hash, const Array *arr) {
    for (size_t i = 0; i < arr->len; i++) {
        hash = fingerprint_hash(hash, (const char *)array_get(arr, i));
    }
    return hash;
}

bool cast_builder_compute_fingerprint(const Builder *b, const Array *sources, String *out_fingerprint, String *out_error) {
    String manifest_path = string_create(NULL);
    fs_path_join(b->project_dir, "Cast.toml", &manifest_path);
    String manifest_content = string_create(NULL);
    if (fs_exists(manifest_path.data) && !fs_read_file(manifest_path.data, &manifest_content)) {
        string_append_fmt(out_error, "could not read manifest `%s` for build fingerprint", manifest_path.data);
        string_free(&manifest_path);
        string_free(&manifest_content);
        return false;
    }
    /* A recipe dependency checkout has no Cast.toml. Its recipe
     * fields are hashed below through flags, sources, exclude,
     * include dirs, libs, and pkg_config. */
    string_free(&manifest_path);

    const Manifest *m = b->manifest;
    const ProfileConfig *profile = b->release ? &m->profile_release : &m->profile_debug;

    uint64_t hash = 1469598103934665603ULL;
    hash = fingerprint_hash(hash, "cast-fingerprint-v1");
    hash = fingerprint_hash(hash, manifest_content.data);
    string_free(&manifest_content);
    hash = fingerprint_hash(hash, b->compiler.path.data);
    hash = fingerprint_hash_array(hash, &b->compiler.prefix_args);

    int64_t compiler_mtime = 0;
    if (fs_get_mtime_ns(b->compiler.path.data, &compiler_mtime)) {
        String mtime_text = string_create(NULL);
        string_append_fmt(&mtime_text, "%lld", (long long)compiler_mtime);
        hash = fingerprint_hash(hash, mtime_text.data);
        string_free(&mtime_text);
    }

    hash = fingerprint_hash(hash, b->release ? "release" : "debug");
    hash = fingerprint_hash(hash, m->package.name.data);
    hash = fingerprint_hash(hash, m->package.lang.data);
    hash = fingerprint_hash(hash, m->package.edition.data);
    hash = fingerprint_hash(hash, m->package.target_type.data);
    hash = fingerprint_hash(hash, m->build.compiler.data);
    hash = fingerprint_hash(hash, m->build.src_dir.data);
    hash = fingerprint_hash(hash, m->build.target_dir.data);
    hash = fingerprint_hash_array(hash, &m->build.flags);
    hash = fingerprint_hash_array(hash, &m->build.cflags);
    hash = fingerprint_hash_array(hash, &m->build.cxxflags);
    hash = fingerprint_hash_array(hash, &m->build.ldflags);
    hash = fingerprint_hash_array(hash, &m->build.include_dirs);
    hash = fingerprint_hash_array(hash, &m->build.libs);
    hash = fingerprint_hash_array(hash, &m->build.sources);
    hash = fingerprint_hash_array(hash, &m->build.exclude);
    hash = fingerprint_hash_array(hash, &m->build.extra_sources);
    hash = fingerprint_hash(hash, m->build.generate_file.data);
    hash = fingerprint_hash_array(hash, &m->build.generate_lines);
    hash = fingerprint_hash_array(hash, &m->build.defines);
    hash = fingerprint_hash_array(hash, &m->build.public_defines);
    hash = fingerprint_hash(hash, m->build.subsystem.data);
    hash = fingerprint_hash_array(hash, &m->build.resources);
    hash = fingerprint_hash_array(hash, sources);

    String profile_text = string_create(NULL);
    string_append_fmt(&profile_text, "%d/%d", profile->opt_level, profile->debug_info ? 1 : 0);
    hash = fingerprint_hash(hash, profile_text.data);
    string_free(&profile_text);
    hash = fingerprint_hash_array(hash, &profile->flags);
    /* A ${CAST_GIT_HEAD} token expands to the current commit, so
     * the fingerprint must move when the commit does. */
    {
        const Array *token_arrays[] = { &m->build.flags, &m->build.cflags, &m->build.cxxflags,
                                        &m->build.defines, &m->build.public_defines, &profile->flags };
        bool uses_token = false;
        for (size_t a = 0; a < sizeof(token_arrays) / sizeof(token_arrays[0]) && !uses_token; a++) {
            for (size_t i = 0; i < token_arrays[a]->len; i++) {
                if (strstr((const char *)array_get(token_arrays[a], i), "${CAST_GIT_HEAD}")) {
                    uses_token = true;
                    break;
                }
            }
        }
        if (uses_token) {
            String commit = string_create(NULL);
            compiler_build_commit(b->project_dir, &commit);
            hash = fingerprint_hash(hash, commit.data);
            string_free(&commit);
        }
    }
    hash = fingerprint_hash_array(hash, &profile->ldflags);
    hash = fingerprint_hash_array(hash, &m->build.pkg_config);
    if (b->dependencies) {
        hash = fingerprint_hash(hash, b->dependencies->fingerprint_input.data);
        hash = fingerprint_hash_array(hash, &b->dependencies->include_dirs);
        hash = fingerprint_hash_array(hash, &b->dependencies->compile_flags);
        hash = fingerprint_hash_array(hash, &b->dependencies->link_args);
        hash = fingerprint_hash(hash, b->dependencies->subsystem.data);
        hash = fingerprint_hash_array(hash, &b->dependencies->resources);
    }

    string_clear(out_fingerprint);
    string_append_fmt(out_fingerprint, "%016llx", (unsigned long long)hash);
    return true;
}

bool cast_builder_recompile_needed(const char *src, const char *obj, const char *depfile, bool force) {
    if (force) return true;
    if (!fs_exists(obj)) return true;
    if (!fs_exists(depfile)) return true;

    int64_t obj_mtime = 0;
    if (!fs_get_mtime_ns(obj, &obj_mtime)) return true;

    int64_t src_mtime = 0;
    if (!fs_get_mtime_ns(src, &src_mtime)) return true;
    if (src_mtime > obj_mtime) return true;

    Array deps = string_array_create();
    if (!cast_depfile_parse_file(depfile, &deps)) {
        string_array_free(&deps);
        return true;
    }

    bool needed = false;
    for (size_t i = 0; i < deps.len; i++) {
        const char *dep = (const char *)array_get(&deps, i);
        int64_t dep_mtime = 0;
        if (!fs_get_mtime_ns(dep, &dep_mtime) || dep_mtime > obj_mtime) {
            needed = true;
            break;
        }
    }
    string_array_free(&deps);
    return needed;
}
