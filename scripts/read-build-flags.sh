# Shared reader for scripts/build-flags.txt, sourced by bootstrap.sh
# and tests/run-unit.sh. Usage:
#   cast_flags_into FLAGS warn warn.gnu
# CAST_BUILD_FLAGS_FILE may override the canonical file path.
# Written for the stock macOS bash 3.2: no mapfile, no namerefs.
cast_build_flags() {
    local wanted="$1"
    local file="${CAST_BUILD_FLAGS_FILE:-}"
    if [ -z "$file" ]; then
        local script_dir
        script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
        file="$script_dir/build-flags.txt"
    fi
    local section="" line
    while IFS= read -r line || [ -n "$line" ]; do
        line="${line%$'\r'}"
        case "$line" in
            ''|'#'*) continue ;;
            '['*']') section="${line:1:${#line}-2}" ;;
            *) if [ "$section" = "$wanted" ]; then printf '%s\n' "$line"; fi ;;
        esac
    done < "$file"
}

# True when the compiler command is GCC (not Clang). Takes the first
# word so "ccache gcc" works.
cast_compiler_is_gnu() {
    local program="${1%% *}"
    local base="${program##*/}"
    case "$base" in
        *clang*) return 1 ;;
        gcc|gcc-*|g++|g++-*|cc|c++|*-gcc|*-gcc-*|*-g++|*-g++-*) return 0 ;;
        *) return 1 ;;
    esac
}

cast_platform_name() {
    case "$(uname -s)" in
        MINGW*|MSYS*|CYGWIN*) printf 'windows\n' ;;
        Darwin) printf 'macos\n' ;;
        *) printf 'linux\n' ;;
    esac
}

# Fill the named array with the flags from each named section, in
# order. Empty sections contribute nothing.
cast_flags_into() {
    local array_name="$1"
    shift
    eval "$array_name=()"
    local section flag
    for section in "$@"; do
        while IFS= read -r flag; do
            if [ -n "$flag" ]; then
                eval "$array_name+=(\"$flag\")"
            fi
        done < <(cast_build_flags "$section")
    done
}

# Warning flags for a compiler command, honouring CAST_WERROR=1.
# Usage: cast_warn_flags_into FLAGS "$CC"
cast_warn_flags_into() {
    if cast_compiler_is_gnu "$2"; then
        cast_flags_into "$1" warn warn.gnu
    else
        cast_flags_into "$1" warn
    fi
    if [ "${CAST_WERROR:-}" = "1" ]; then
        eval "$1+=(-Werror)"
    fi
}
