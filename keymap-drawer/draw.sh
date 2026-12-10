#!/usr/bin/env bash
# Regenerate keymap-drawer/apiaster.svg from config/apiaster.keymap.
# Uses keymap-drawer from the .zmk venv with default settings: everything shown is inferred from the keymap.
set -euo pipefail
DIR="$(cd "$(dirname "$0")" && pwd)"
REPO="$(dirname "$DIR")"
KEYMAP="$REPO/.zmk/.venv/bin/keymap"
LAYOUT="$REPO/.zmk/zmk-apiaster-module/boards/shields/apiaster/apiaster-layouts.dtsi"

"$KEYMAP" parse -z "$REPO/config/apiaster.keymap" -c 12 > "$DIR/apiaster.yaml"
"$KEYMAP" draw -d "$LAYOUT" -l physical_layout0 "$DIR/apiaster.yaml" > "$DIR/apiaster.svg"
echo "Wrote $DIR/apiaster.svg"
