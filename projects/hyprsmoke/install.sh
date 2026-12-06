#!/bin/bash
# Build hyprsmoke and install it to ~/.local/lib/hyprsmoke/hyprsmoke.so.
#
#   ./install.sh           build + install (takes effect on the next config load)
#   ./install.sh --reload  also swap it into the running Hyprland right now
#
# `install` writes a new file instead of overwriting the old one in place, so
# a copy Hyprland already has loaded is never modified under it.
set -euo pipefail

cd "$(dirname "$(readlink -f "$0")")"
DEST="$HOME/.local/lib/hyprsmoke/hyprsmoke.so"

cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release >/dev/null
cmake --build build
install -Dm755 build/hyprsmoke.so "$DEST"
echo "installed $DEST"

if [[ ${1:-} == --reload ]]; then
  # glibc never really unloads this .so (C++ inline globals are "unique"
  # symbols), so loading the same path again returns the old copy. Load a
  # uniquely named copy instead; the next login loads $DEST as usual.
  LIVE_DIR="$(dirname "$DEST")/live"
  mkdir -p "$LIVE_DIR"
  LIVE="$LIVE_DIR/hyprsmoke-$(date +%s%N).so"
  install -m755 build/hyprsmoke.so "$LIVE"

  for old in "$DEST" "$LIVE_DIR"/hyprsmoke-*.so; do
    [[ $old == "$LIVE" ]] && continue
    hyprctl plugin unload "$old" >/dev/null 2>&1 || true
  done
  hyprctl plugin load "$LIVE"
  # Keep only the copy that is loaded now.
  find "$LIVE_DIR" -name 'hyprsmoke-*.so' ! -path "$LIVE" -delete
fi
