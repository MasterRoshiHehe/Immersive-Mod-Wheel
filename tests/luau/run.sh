#!/usr/bin/env bash
# Runs mod_wheel.luau and the example against a stand-in for the game. LUAU=<path to luau> tests/luau/run.sh
set -euo pipefail
cd "$(dirname "$0")"
all="$(mktemp --suffix .luau)"
trap 'rm -f "$all"' EXIT
cat mock_head.luau ../../scripts/mod_wheel.luau driver.luau > "$all"
"${LUAU:-luau}" "$all"
