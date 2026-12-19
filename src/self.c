#include "self.h"
#include "self_internal.h"
#include "colors.h"
#include "fs.h"
#include "registry_internal.h"
#include "sha256.h"
#include "version.h"
#include <stdlib.h>
#include <string.h>
#ifndef _WIN32
#include <sys/stat.h>
#endif

static void installer_hint(void) {
#ifdef _WIN32
    print_help_hint("rerun the installer: irm https://raw.githubusercontent.com/farhaanaliii/cast/main/install.ps1 | iex");
#else
    print_help_hint("rerun the installer: curl -LsSf https://raw.githubusercontent.com/farhaanaliii/cast/main/install.sh | sh");
#endif
}

bool cmd_self_update(bool check_only) {
    const char *asset = cast_self_asset_name();
    if (!asset) {
        print_error("no prebuilt cast for this platform, build from source instead");
        return false;
    }
    const char *repo = getenv("CAST_REPO");
    if (!repo || repo[0] == '\0') repo = "farhaanaliii/cast";
    const char *base = getenv("CAST_SELF_UPDATE_BASE");
    if (base && base[0] == '\0') base = NULL;

    String exe = string_create(NULL);
    if (!cast_self_exe_path(&exe)) {
        print_error("cannot find the running cast binary");
        string_free(&exe);
        return false;
    }
    String exe_dir = string_create(NULL);
    if (!fs_path_parent(exe.data, &exe_dir)) string_append_str(&exe_dir, exe.data);
    if (!check_only && !cast_self_dir_writable(exe_dir.data)) {
        print_error("cannot write to `%s`, self update needs a writable install directory", exe_dir.data);
        installer_hint();
        string_free(&exe_dir);
        string_free(&exe);
        return false;
    }

    const char *temp_base = getenv("TMPDIR");
    if (!temp_base || temp_base[0] == '\0') temp_base = getenv("TEMP");
    if (!temp_base || temp_base[0] == '\0') temp_base = getenv("TMP");
    if (!temp_base || temp_base[0] == '\0') temp_base = exe_dir.data;
    String tmp = string_create(NULL);
    fs_path_join(temp_base, ".cast-update", &tmp);
    string_append_fmt(&tmp, "-%ld", fs_process_id());
    (void)fs_remove_all(tmp.data);
    String err = string_create(NULL);
    if (!fs_mkdir_p_error(tmp.data, &err)) {
        print_error("could not create update directory %s", err.data);
        string_free(&err);
        string_free(&tmp);
        string_free(&exe_dir);
        string_free(&exe);
        return false;
    }
    string_free(&err);

    bool ok = false;
    String tag = string_create(NULL);
    String tags = string_create(NULL);
    print_status("Checking", COLOR_BOLD_CYAN, "for updates");
    err = string_create(NULL);
    if (base) {
        String tags_url = string_create(NULL);
        cast_self_join_url(base, "tags.txt", &tags_url);
        String tags_path = string_create(NULL);
        fs_path_join(tmp.data, "tags.txt", &tags_path);
        bool listed = cast_self_download(tags_url.data, tags_path.data, &err) &&
                      fs_read_file(tags_path.data, &tags);
        string_free(&tags_url);
        string_free(&tags_path);
        if (!listed) {
            if (err.len == 0) string_append_str(&err, "could not read the release tag list");
            print_error_string(&err);
            string_free(&tags);
            goto done;
        }
    } else {
        String repo_url = string_create(NULL);
        string_append_fmt(&repo_url, "https://github.com/%s.git", repo);
        bool listed = cast_self_list_tags(repo_url.data, &tags, &err);
        string_free(&repo_url);
        if (!listed) {
            print_error_string(&err);
            string_free(&tags);
            goto done;
        }
    }
    bool selected = cast_self_select_tag(tags.data, CAST_VERSION, &tag);
    string_free(&tags);
    if (!selected) {
        print_error("no cast release found for this channel");
        goto done;
    }
    if (cast_version_compare(tag.data, CAST_VERSION) != 1) {
        print_status("Finished", COLOR_BOLD_GREEN, "cast is up to date (v%s)", CAST_VERSION);
        ok = true;
        goto done;
    }
    if (check_only) {
        print_status("Available", COLOR_BOLD_CYAN, "cast %s (run `cast self update`)", tag.data);
        ok = true;
        goto done;
    }

    String download_base = string_create(NULL);
    if (base) {
        cast_self_join_url(base, tag.data, &download_base);
    } else {
        string_append_fmt(&download_base, "https://github.com/%s/releases/download/%s", repo, tag.data);
    }
    String asset_url = string_create(NULL);
    cast_self_join_url(download_base.data, asset, &asset_url);
    String sums_url = string_create(NULL);
    cast_self_join_url(download_base.data, "SHA256SUMS.txt", &sums_url);
    string_free(&download_base);

    print_status("Downloading", COLOR_BOLD_CYAN, "cast %s", tag.data);
    String archive_path = string_create(NULL);
    fs_path_join(tmp.data, asset, &archive_path);
    String sums_path = string_create(NULL);
    fs_path_join(tmp.data, "SHA256SUMS.txt", &sums_path);
    string_clear(&err);
    if (!cast_self_download(asset_url.data, archive_path.data, &err) ||
        !cast_self_download(sums_url.data, sums_path.data, &err)) {
        print_error_string(&err);
        string_free(&asset_url);
        string_free(&sums_url);
        string_free(&archive_path);
        string_free(&sums_path);
        goto done;
    }
    string_free(&asset_url);
    string_free(&sums_url);

    String expected = string_create(NULL);
    String actual = string_create(NULL);
    if (!cast_self_expected_checksum(sums_path.data, asset, &expected)) {
        print_error("`%s` not found in SHA256SUMS.txt", asset);
        string_free(&expected);
        string_free(&actual);
        string_free(&archive_path);
        string_free(&sums_path);
        goto done;
    }
    if (!cast_sha256_file_hex(archive_path.data, &actual) || !string_equals(&actual, expected.data)) {
        print_error("checksum mismatch for `%s`, not installing", asset);
        string_free(&expected);
        string_free(&actual);
        string_free(&archive_path);
        string_free(&sums_path);
        goto done;
    }
    string_free(&expected);
    string_free(&actual);
    string_free(&sums_path);

    string_clear(&err);
    if (!cast_self_extract(archive_path.data, tmp.data, &err)) {
        print_error_string(&err);
        string_free(&archive_path);
        goto done;
    }
    string_free(&archive_path);

    String downloaded = string_create(NULL);
    fs_path_join(tmp.data, cast_self_binary_name(), &downloaded);
    if (!fs_is_file(downloaded.data)) {
        print_error("release archive does not contain `%s`", cast_self_binary_name());
        string_free(&downloaded);
        goto done;
    }
#ifndef _WIN32
    (void)chmod(downloaded.data, 0755);
#endif
    if (!cast_self_version_matches(downloaded.data, tag.data)) {
        print_error("downloaded binary does not report version %s, not installing", tag.data);
        string_free(&downloaded);
        goto done;
    }

    print_status("Installing", COLOR_BOLD_GREEN, "cast %s", tag.data);
    string_clear(&err);
    if (!cast_self_replace_binary(downloaded.data, exe.data, &err)) {
        print_error_string(&err);
        installer_hint();
        string_free(&downloaded);
        goto done;
    }
    string_free(&downloaded);
    print_status("Finished", COLOR_BOLD_GREEN, "cast updated to %s", tag.data);
    ok = true;

done:
    string_free(&err);
    string_free(&tag);
    (void)fs_remove_all(tmp.data);
    string_free(&tmp);
    string_free(&exe_dir);
    string_free(&exe);
    return ok;
}
