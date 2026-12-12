#!/usr/bin/env bash
# Omaflash installer: builds from source and installs to ~/.local.
#   curl -fsSL https://raw.githubusercontent.com/AhmadRun/omaflash/main/install.sh | bash
#   curl -fsSL https://raw.githubusercontent.com/AhmadRun/omaflash/main/install.sh | bash -s -- --uninstall
set -euo pipefail

REPO="https://github.com/AhmadRun/omaflash.git"
SRC="${XDG_CACHE_HOME:-$HOME/.cache}/omaflash-src"
PREFIX="$HOME/.local"

bold() { printf '\033[1m%s\033[0m\n' "$*"; }
fail() { printf '\033[31merror:\033[0m %s\n' "$*" >&2; exit 1; }

if [[ "${1:-}" == "--uninstall" ]]; then
  bold "Removing Omaflash"
  rm -f "$PREFIX/bin/omaflash" "$PREFIX/share/applications/omaflash.desktop" \
        "$PREFIX/share/icons/hicolor/scalable/apps/omaflash.svg"
  rm -rf "$PREFIX/share/licenses/omaflash"
  echo "Done. Downloaded images in ~/Downloads/omaflash were kept."
  exit 0
fi

command -v pacman >/dev/null || fail "Omaflash needs Arch Linux or Omarchy (pacman not found)."

bold "1/4  Installing build tools"
DEPS=(gcc make pkgconf git cmake qt6-base qt6-declarative qt6-svg qt6-wayland xz udisks2 exfatprogs dosfstools)
# Only ask for sudo when something is actually missing (Omarchy has it all).
if pacman -T "${DEPS[@]}" >/dev/null 2>&1; then
  echo "All already installed."
else
  sudo pacman -S --needed --noconfirm "${DEPS[@]}"
fi

bold "2/4  Getting the source"
if [[ -d "$SRC/.git" ]]; then
  git -C "$SRC" pull --ff-only
else
  git clone --depth 1 "$REPO" "$SRC"
fi

bold "3/4  Building"
cmake -S "$SRC" -B "$SRC/build" -DCMAKE_BUILD_TYPE=Release >/dev/null
cmake --build "$SRC/build" --target omaflash -j"$(nproc)"

bold "4/4  Installing to $PREFIX"
cmake --install "$SRC/build" --prefix "$PREFIX" >/dev/null
if command -v update-desktop-database >/dev/null; then
  update-desktop-database "$PREFIX/share/applications" || true
fi

bold "Omaflash is installed. Open it from the app launcher (Super + Space) or run: omaflash"
