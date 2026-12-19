#!/usr/bin/env bash
# Black-box test matrix, split by area under tests/matrix/.
# Areas run in order in one shell and share fixtures; the harness
# holds the check helpers and fixture builders they share.
# Usage: bash tests/matrix.sh <path-to-cast>

matrix_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/matrix"
# shellcheck source=tests/matrix/harness.sh
source "$matrix_dir/harness.sh"
# shellcheck source=tests/matrix/basic.sh
source "$matrix_dir/basic.sh"
# shellcheck source=tests/matrix/git-registry.sh
source "$matrix_dir/git-registry.sh"
# shellcheck source=tests/matrix/recipes.sh
source "$matrix_dir/recipes.sh"
# shellcheck source=tests/matrix/self.sh
source "$matrix_dir/self.sh"

echo ""
echo "matrix: $passed passed, $skipped skipped, $failed failed"
if [ "$failed" -ne 0 ]; then
    exit 1
fi
