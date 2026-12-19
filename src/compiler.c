#include "compiler.h"
#include "compiler_internal.h"
#include "manifest_internal.h"
#include "fs.h"
#include "colors.h"
#include "process.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>


static bool is_commit_hash(const char *text) {
    size_t len = strlen(text);
    if (len < 7 || len > 64) return false;
    for (size_t i = 0; i < len; i++) {
        if (!isxdigit((unsigned char)text[i])) return false;
    }
    return true;
}

void compiler_build_commit(const char *project_dir, String *out_commit) {
    string_clear(out_commit);
    const char *env_commit = getenv("CAST_BUILD_COMMIT");
    if (env_commit && is_commit_hash(env_commit)) {
        string_append_str(out_commit, env_commit);
        return;
    }
    String git_path = string_create(NULL);
    if (project_dir && fs_which("git", &git_path)) {
        Array args = string_array_create();
        string_array_push(&args, "-C");
        string_array_push(&args, project_dir);
        string_array_push(&args, "rev-parse");
        string_array_push(&args, "HEAD");
        ProcessResult res = process_run(git_path.data, &args);
        string_array_free(&args);
        if (res.exit_code == 0) {
            string_trim(&res.stdout_buf);
            if (is_commit_hash(res.stdout_buf.data)) {
                string_append_str(out_commit, res.stdout_buf.data);
            }
        }
        process_result_free(&res);
    }
    string_free(&git_path);
    if (out_commit->len == 0) string_append_str(out_commit, "unknown");
}

void cast_compiler_push_expanded_flag(Array *args, const char *flag, const char *project_dir) {
    const char *token = "${CAST_GIT_HEAD}";
    const char *hit = strstr(flag, token);
    if (!hit) {
        string_array_push(args, flag);
        return;
    }
    String commit = string_create(NULL);
    compiler_build_commit(project_dir, &commit);
    String expanded = string_create(NULL);
    const char *cursor = flag;
    while (hit) {
        for (const char *p = cursor; p < hit; p++) string_append_char(&expanded, *p);
        string_append_str(&expanded, commit.data);
        cursor = hit + strlen(token);
        hit = strstr(cursor, token);
    }
    string_append_str(&expanded, cursor);
    string_array_push(args, expanded.data);
    string_free(&expanded);
    string_free(&commit);
}

void cast_compiler_push_expanded_flags(Array *args, const Array *flags, const char *project_dir) {
    for (size_t i = 0; i < flags->len; i++) {
        cast_compiler_push_expanded_flag(args, (const char *)array_get(flags, i), project_dir);
    }
}

static void push_define_flags(Array *args, const Array *defines, const char *project_dir) {
    for (size_t i = 0; i < defines->len; i++) {
        String flag = string_create(NULL);
        string_append_fmt(&flag, "-D%s", string_array_get(defines, i));
        cast_compiler_push_expanded_flag(args, flag.data, project_dir);
        string_free(&flag);
    }
}

void compiler_free(Compiler *compiler) {
    string_free(&compiler->path);
    string_array_free(&compiler->prefix_args);
}

/* Cast drives GCC/Clang-style flags and depfiles. MSVC cl.exe speaks
 * a different flag language, so it is rejected plainly instead of
 * failing later with unreadable compiler errors. */
static bool is_msvc_name(const char *name) {
    String base = string_create(NULL);
    fs_path_basename(name, &base);
    for (size_t i = 0; i < base.len; i++) {
        base.data[i] = (char)tolower((unsigned char)base.data[i]);
    }
    bool msvc = strcmp(base.data, "cl") == 0 || strcmp(base.data, "cl.exe") == 0 ||
                strcmp(base.data, "clang-cl") == 0 || strcmp(base.data, "clang-cl.exe") == 0;
    string_free(&base);
    return msvc;
}

static bool resolve_compiler_command(const char *command, const char *source, bool is_cpp,
                                     Compiler *out_compiler, String *out_error) {
    /* Split "ccache gcc" into program plus prefix arguments. */
    Array tokens = string_array_create();
    String token = string_create(NULL);
    for (const char *p = command; ; p++) {
        if (*p == '\0' || isspace((unsigned char)*p)) {
            if (token.len > 0) {
                string_array_push(&tokens, token.data);
                string_clear(&token);
            }
            if (*p == '\0') break;
        } else {
            string_append_char(&token, *p);
        }
    }
    string_free(&token);
    if (tokens.len == 0) {
        string_append_fmt(out_error, "%s is set but empty, set it to a compiler or unset it", source);
        string_array_free(&tokens);
        return false;
    }
    const char *program = (const char *)array_get(&tokens, 0);
    const char *real = tokens.len > 1 ? (const char *)array_get(&tokens, 1) : program;
    if (is_msvc_name(real) || is_msvc_name(program)) {
        string_append_fmt(out_error, "MSVC (cl.exe) is not supported: Cast needs a GCC or Clang style compiler, install MinGW gcc or clang and set %s to it", source);
        string_array_free(&tokens);
        return false;
    }
    String path = string_create(NULL);
    if (!fs_which(program, &path)) {
        string_append_fmt(out_error, "compiler `%s` from %s was not found on PATH", program, source);
        string_free(&path);
        string_array_free(&tokens);
        return false;
    }
    out_compiler->path = path;
    out_compiler->prefix_args = string_array_create();
    for (size_t i = 1; i < tokens.len; i++) {
        string_array_push(&out_compiler->prefix_args, (const char *)array_get(&tokens, i));
    }
    out_compiler->is_cpp = is_cpp;
    string_array_free(&tokens);
    return true;
}

bool compiler_discover(const Manifest *manifest, Compiler *out_compiler, String *out_error) {
    out_compiler->path = string_create(NULL);
    out_compiler->prefix_args = string_array_create();
    out_compiler->is_cpp = false;
    String lang_lower = string_clone(&manifest->package.lang);
    for (size_t i = 0; i < lang_lower.len; i++) {
        lang_lower.data[i] = (char)tolower((unsigned char)lang_lower.data[i]);
    }
    bool is_cpp = !string_equals(&lang_lower, "c");
    string_free(&lang_lower);

    /* Precedence: manifest compiler, then CC/CXX, then auto-detect
     * g++/clang++/c++ or gcc/clang/cc in that order. */
    const char *configured = manifest->build.compiler.data;
    if (configured && strcmp(configured, "auto") != 0) {
        string_free(&out_compiler->path);
        string_array_free(&out_compiler->prefix_args);
        return resolve_compiler_command(configured, "the manifest `compiler` setting", is_cpp, out_compiler, out_error);
    }

    const char *env_name = is_cpp ? "CXX" : "CC";
    const char *env_value = getenv(env_name);
    if (env_value) {
        string_free(&out_compiler->path);
        string_array_free(&out_compiler->prefix_args);
        return resolve_compiler_command(env_value, env_name, is_cpp, out_compiler, out_error);
    }

    const char *candidates_cpp[] = { "g++", "clang++", "c++" };
    const char *candidates_c[] = { "gcc", "clang", "cc" };
    const char **candidates = is_cpp ? candidates_cpp : candidates_c;
    for (size_t i = 0; i < 3; i++) {
        String path = string_create(NULL);
        if (fs_which(candidates[i], &path)) {
            string_free(&out_compiler->path);
            out_compiler->path = path;
            out_compiler->is_cpp = is_cpp;
            return true;
        }
        string_free(&path);
    }

    string_append_fmt(out_error, "no suitable %s compiler found on PATH (tried %s, %s, %s; or set %s)",
                      is_cpp ? "C++" : "C", candidates[0], candidates[1], candidates[2], env_name);
    return false;
}

/* Child tools get paths relative to the working directory: the
 * MinGW assembler mangles non-ASCII bytes in absolute paths, and
 * absolute paths also blow the 260 character limit in long project
 * trees. The working directory is the consumer project root for
 * every build, dependency builds included, so relative arguments
 * resolve the same for the compiler, linker, archiver, and the
 * depfiles the compiler writes back. */
void cast_compiler_push_path_arg(Array *args, const char *path) {
    String rel = string_create(NULL);
    fs_path_relative_to_cwd(path, &rel);
    string_array_push(args, rel.data);
    string_free(&rel);
}

void cast_compiler_push_prefixed_path_arg(Array *args, const char *prefix, const char *path) {
    String rel = string_create(NULL);
    fs_path_relative_to_cwd(path, &rel);
    String flag = string_create(NULL);
    string_append_fmt(&flag, "%s%s", prefix, rel.data);
    string_array_push(args, flag.data);
    string_free(&rel);
    string_free(&flag);
}

static bool path_needs_relative(const char *path) {
    if (strlen(path) > 240) return true;
    for (const unsigned char *p = (const unsigned char *)path; *p; p++) {
        if (*p >= 0x80) return true;
    }
    return false;
}

/* Flags Cast did not construct, from pkg-config, dependency
 * ldflags, or the manifest, keep their exact form unless they carry
 * a path a child tool would mangle or reject for length. An rpath
 * is runtime state, so it becomes $ORIGIN-relative instead of
 * working-directory-relative. */
void cast_compiler_push_maybe_relative_flag(Array *args, const char *flag, const char *out_bin) {
    const char *prefixes[] = { "-I", "-L", "-Wl,--out-implib," };
    for (size_t i = 0; i < sizeof(prefixes) / sizeof(prefixes[0]); i++) {
        size_t prefix_len = strlen(prefixes[i]);
        if (strncmp(flag, prefixes[i], prefix_len) == 0 && fs_path_is_absolute(flag + prefix_len) &&
            path_needs_relative(flag + prefix_len)) {
            cast_compiler_push_prefixed_path_arg(args, prefixes[i], flag + prefix_len);
            return;
        }
    }
    const char *rpath_prefix = "-Wl,-rpath,";
    size_t rpath_len = strlen(rpath_prefix);
    if (out_bin && strncmp(flag, rpath_prefix, rpath_len) == 0 &&
        fs_path_is_absolute(flag + rpath_len) && path_needs_relative(flag + rpath_len)) {
        String out_dir = string_create(out_bin);
        char *slash = strrchr(out_dir.data, '/');
        char *backslash = strrchr(out_dir.data, '\\');
        char *cut = slash > backslash ? slash : backslash;
        if (cut && cut != out_dir.data) {
            *cut = '\0';
            out_dir.len = strlen(out_dir.data);
            String rel = string_create(NULL);
            fs_path_relative_to(out_dir.data, flag + rpath_len, &rel);
            if (!fs_path_is_absolute(rel.data)) {
                String rewritten = string_create(NULL);
#if defined(__APPLE__)
                string_append_fmt(&rewritten, "-Wl,-rpath,@executable_path/%s", rel.data);
#else
                string_append_fmt(&rewritten, "-Wl,-rpath,$ORIGIN/%s", rel.data);
#endif
                string_array_push(args, rewritten.data);
                string_free(&rewritten);
                string_free(&rel);
                string_free(&out_dir);
                return;
            }
            string_free(&rel);
        }
        string_free(&out_dir);
    }
    string_array_push(args, flag);
}

static void apply_common_flags(Array *args, const Compiler *compiler, const Manifest *manifest, const char *project_dir, bool release, const Array *extra_include_dirs, const Array *extra_flags) {
    const char *target_type = manifest->package.target_type.data;
    if (cast_is_dylib_target(target_type)) {
        string_array_push(args, "-fPIC");
    }

    const char *edition = manifest->package.edition.data;
    if (edition && strlen(edition) > 0) {
        String std_flag = string_create(NULL);
        string_append_fmt(&std_flag, "-std=%s", edition);
        string_array_push(args, std_flag.data);
        string_free(&std_flag);
    }

    if (manifest->build.generate_file.len > 0) {
        String generated_dir = string_create(NULL);
        fs_path_join(project_dir, manifest->build.target_dir.data, &generated_dir);
        String profile_dir = string_create(NULL);
        fs_path_join(generated_dir.data, release ? "release" : "debug", &profile_dir);
        String include_dir = string_create(NULL);
        fs_path_join(profile_dir.data, "generated", &include_dir);
        cast_compiler_push_prefixed_path_arg(args, "-I", include_dir.data);
        string_free(&generated_dir);
        string_free(&profile_dir);
        string_free(&include_dir);
    }

    for (size_t i = 0; i < manifest->build.include_dirs.len; i++) {
        const char *inc = (const char *)array_get(&manifest->build.include_dirs, i);
        String full_inc = string_create(NULL);
        if (!fs_path_is_absolute(inc)) {
            fs_path_join(project_dir, inc, &full_inc);
        } else {
            string_append_str(&full_inc, inc);
        }
        cast_compiler_push_prefixed_path_arg(args, "-I", full_inc.data);
        string_free(&full_inc);
    }

    if (extra_include_dirs) {
        for (size_t i = 0; i < extra_include_dirs->len; i++) {
            cast_compiler_push_prefixed_path_arg(args, "-I", (const char *)array_get(extra_include_dirs, i));
        }
    }

    cast_compiler_push_expanded_flags(args, &manifest->build.flags, project_dir);

    push_define_flags(args, &manifest->build.defines, project_dir);
    push_define_flags(args, &manifest->build.public_defines, project_dir);

    if (extra_flags) {
        for (size_t i = 0; i < extra_flags->len; i++) {
            cast_compiler_push_maybe_relative_flag(args, (const char *)array_get(extra_flags, i), NULL);
        }
    }

    if (compiler->is_cpp) {
        cast_compiler_push_expanded_flags(args, &manifest->build.cxxflags, project_dir);
    } else {
        cast_compiler_push_expanded_flags(args, &manifest->build.cflags, project_dir);
    }

    const ProfileConfig *profile = release ? &manifest->profile_release : &manifest->profile_debug;
    String opt_flag = string_create(NULL);
    string_append_fmt(&opt_flag, "-O%d", profile->opt_level);
    string_array_push(args, opt_flag.data);
    string_free(&opt_flag);

    cast_compiler_push_expanded_flags(args, &profile->flags, project_dir);
}

void compiler_print_command(const Compiler *compiler, const Array *args) {
    String formatted = process_format_cmd(compiler->path.data, args);
    print_status("Running", COLOR_BOLD_GREEN, "`%s`", formatted.data);
    string_free(&formatted);
}

Array cast_compiler_args_with_prefix(const Compiler *compiler) {
    Array args = string_array_create();
    for (size_t i = 0; i < compiler->prefix_args.len; i++) {
        string_array_push(&args, (const char *)array_get(&compiler->prefix_args, i));
    }
    return args;
}

Array compiler_compile_args(const Compiler *compiler, const Manifest *manifest, const char *project_dir, const char *src, const char *out_obj, const char *depfile, bool release, const Array *extra_include_dirs, const Array *extra_flags) {
    Array args = cast_compiler_args_with_prefix(compiler);
    if (depfile) {
        string_array_push(&args, "-MMD");
        string_array_push(&args, "-MP");
        string_array_push(&args, "-MF");
        cast_compiler_push_path_arg(&args, depfile);
    }
    string_array_push(&args, "-c");
    cast_compiler_push_path_arg(&args, src);
    string_array_push(&args, "-o");
    cast_compiler_push_path_arg(&args, out_obj);

    apply_common_flags(&args, compiler, manifest, project_dir, release, extra_include_dirs, extra_flags);
    return args;
}

Array compiler_check_args(const Compiler *compiler, const Manifest *manifest, const char *project_dir, const char *src, bool release, const Array *extra_include_dirs, const Array *extra_flags) {
    Array args = cast_compiler_args_with_prefix(compiler);
    string_array_push(&args, "-fsyntax-only");
    cast_compiler_push_path_arg(&args, src);
    apply_common_flags(&args, compiler, manifest, project_dir, release, extra_include_dirs, extra_flags);
    return args;
}
