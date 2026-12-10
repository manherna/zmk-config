#!/usr/bin/env bash
# Host test for src/battery_liion_curve.c: compiles the real driver against
# stand-in Zephyr headers (stubs/) and a fake voltage source, then runs it.
set -euo pipefail
DIR="$(cd "$(dirname "$0")" && pwd)"
SRC="$(cd "$DIR/../../src" && pwd)"
OUT="$(mktemp -d)"
trap 'rm -rf "$OUT"' EXIT
gcc -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined \
  -I "$DIR/stubs" -I "$SRC" -o "$OUT/test" "$DIR/test_liion_curve.c"
"$OUT/test"
