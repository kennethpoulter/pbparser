#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
#
# Run Zephyr Ztest on native_sim with gcov coverage enabled and print a
# line + branch coverage summary for pbparser source files.

set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${REPO_ROOT}/build-coverage"
COV_DIR="${REPO_ROOT}/coverage"
WEST_BIN="${WEST_BIN:-west}"

if [[ -z "${ZEPHYR_BASE:-}" ]]; then
	echo "ERROR: ZEPHYR_BASE is not set (e.g. export ZEPHYR_BASE=/path/to/zephyrproject/zephyr)" >&2
	exit 1
fi

rm -rf "${BUILD_DIR}" "${COV_DIR}"
mkdir -p "${COV_DIR}"

"${WEST_BIN}" build -p always -b native_sim -d "${BUILD_DIR}" "${REPO_ROOT}/tests/unit" \
	-t run -- -DEXTRA_CONF_FILE=coverage.conf

PB_OBJ_DIR="${BUILD_DIR}/modules/pbparser/CMakeFiles/pbparser.dir"

echo ""
echo "=== gcov Line & Branch Coverage (pbparser) ==="
mapfile -t OBJ_FILES < <(find "${PB_OBJ_DIR}" -type f \( -name 'pb_parser.c.obj' -o -name 'k_pb_parser.c.obj' \) | sort)
if [[ ${#OBJ_FILES[@]} -eq 0 ]]; then
	echo "ERROR: No pbparser object files found under ${PB_OBJ_DIR}" >&2
	exit 1
fi
(
	cd "${COV_DIR}"
	gcov -b -c "${OBJ_FILES[@]}"
)

if command -v lcov >/dev/null 2>&1 && command -v genhtml >/dev/null 2>&1; then
	lcov --capture --directory "${PB_OBJ_DIR}" \
		--output-file "${COV_DIR}/lcov.info" \
		--rc branch_coverage=1 --quiet
	genhtml "${COV_DIR}/lcov.info" \
		--output-directory "${COV_DIR}/html" \
		--branch-coverage --quiet
	echo "HTML report generated at: ${COV_DIR}/html/index.html"
fi
