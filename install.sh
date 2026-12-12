#!/usr/bin/env bash
# Omaflash installer: installs the build tools with your distribution's
# package manager, builds Omaflash from source, and installs it to ~/.local.
#
#   curl -fsSL https://raw.githubusercontent.com/AhmadRun/omaflash/main/install.sh | bash
#   curl -fsSL https://raw.githubusercontent.com/AhmadRun/omaflash/main/install.sh | bash -s -- --uninstall
#
# Works on Arch/Omarchy/Manjaro/EndeavourOS/CachyOS, Fedora/RHEL-likes,
# Debian/Ubuntu/Mint/Pop!_OS, openSUSE, Alpine, Void and Solus. Needs Qt 6.5
# or newer, so very old releases (Debian 12, Ubuntu 24.04) can't build it.
set -euo pipefail

REPO="${OMAFLASH_REPO:-https://github.com/AhmadRun/omaflash.git}"
SRC="${XDG_CACHE_HOME:-$HOME/.cache}/omaflash-src"
PREFIX="${OMAFLASH_PREFIX:-$HOME/.local}"

bold() { printf '\033[1m%s\033[0m\n' "$*"; }
warn() { printf '\033[33m%s\033[0m\n' "$*" >&2; }
fail() { printf '\033[31merror:\033[0m %s\n' "$*" >&2; exit 1; }

if [[ "${1:-}" == "--uninstall" ]]; then
  bold "Removing Omaflash"
  rm -f "$PREFIX/bin/omaflash" "$PREFIX/share/applications/omaflash.desktop" \
        "$PREFIX/share/icons/hicolor/scalable/apps/omaflash.svg"
  rm -rf "$PREFIX/share/licenses/omaflash" "$SRC"
  echo "Done. Downloaded images in ~/Downloads/omaflash were kept."
  exit 0
fi

# Run as root, or through sudo or doas.
if [[ $EUID -eq 0 ]]; then
  as_root() { "$@"; }
elif command -v sudo >/dev/null; then
  as_root() { sudo "$@"; }
elif command -v doas >/dev/null; then
  as_root() { doas "$@"; }
else
  fail "Need sudo or doas to install the build tools."
fi

bold "1/4  Installing build tools"
if command -v pacman >/dev/null; then
  deps=(gcc make pkgconf git cmake qt6-base qt6-declarative qt6-svg qt6-wayland xz udisks2 exfatprogs dosfstools)
  if pacman -T "${deps[@]}" >/dev/null 2>&1; then
    echo "All already installed."
  else
    as_root pacman -Syu --needed --noconfirm "${deps[@]}"
  fi
elif command -v apt-get >/dev/null; then
  as_root apt-get update
  as_root env DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    build-essential git ca-certificates cmake pkg-config liblzma-dev \
    qt6-base-dev qt6-declarative-dev qt6-wayland libqt6svg6 \
    qml6-module-qtquick qml6-module-qtquick-controls qml6-module-qtquick-layouts \
    qml6-module-qtquick-templates qml6-module-qtquick-window qml6-module-qtqml-workerscript \
    udisks2 exfatprogs dosfstools
  # The SVG icon plugin is split out on newer releases only.
  as_root env DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends qt6-svg-plugins 2>/dev/null || true
elif command -v dnf >/dev/null; then
  as_root dnf install -y gcc-c++ make git cmake pkgconf-pkg-config xz-devel \
    qt6-qtbase-devel qt6-qtdeclarative-devel qt6-qtsvg qt6-qtwayland \
    udisks2 exfatprogs dosfstools
elif command -v zypper >/dev/null; then
  as_root zypper --non-interactive install gcc-c++ make git cmake pkgconf xz-devel \
    qt6-base-devel qt6-concurrent-devel qt6-dbus-devel qt6-network-devel qt6-test-devel \
    qt6-declarative-devel qt6-quickcontrols2-devel qt6-svg-devel qt6-wayland \
    udisks2 exfatprogs dosfstools
elif command -v apk >/dev/null; then
  as_root apk add build-base git cmake samurai pkgconf xz-dev \
    qt6-qtbase-dev qt6-qtdeclarative-dev qt6-qtsvg qt6-qtwayland \
    udisks2 exfatprogs dosfstools
elif command -v xbps-install >/dev/null; then
  as_root xbps-install -Sy base-devel git cmake pkg-config liblzma-devel \
    qt6-base-devel qt6-declarative-devel qt6-svg qt6-wayland \
    udisks2 exfatprogs dosfstools
elif command -v eopkg >/dev/null; then
  as_root eopkg install -y -c system.devel
  as_root eopkg install -y git cmake xz-devel qt6-base-devel qt6-declarative-devel \
    qt6-svg qt6-wayland udisks exfatprogs dosfstools
else
  warn "Unknown package manager. Install these yourself, then run this script again:"
  warn "  a C++ compiler, git, cmake, pkg-config, liblzma (xz) headers, Qt 6.5+ (base,"
  warn "  declarative, svg, wayland), udisks2, exfatprogs, dosfstools"
fi

# Some distributions name the Qt 6 qmake differently; any one tells the version.
qt_version=""
for q in qmake6 qmake-qt6 /usr/lib/qt6/bin/qmake /usr/lib64/qt6/bin/qmake /usr/lib/qt6/bin/qmake6 qmake; do
  if command -v "$q" >/dev/null && v=$("$q" -query QT_VERSION 2>/dev/null) && [[ $v == 6.* ]]; then
    qt_version=$v
    break
  fi
done
if [[ -n $qt_version ]]; then
  minor=$(cut -d. -f2 <<<"$qt_version")
  ((minor >= 5)) || fail "Qt $qt_version is too old; Omaflash needs Qt 6.5 or newer. Please upgrade your distribution."
  echo "Qt $qt_version"
fi

bold "2/4  Getting the source"
if [[ -d "$SRC/.git" ]]; then
  git -C "$SRC" pull --ff-only
else
  rm -rf "$SRC"
  git clone --depth 1 "$REPO" "$SRC"
fi

bold "3/4  Building"
cmake -S "$SRC" -B "$SRC/build" -DCMAKE_BUILD_TYPE=Release >/dev/null
cmake --build "$SRC/build" --target omaflash -j"$(nproc 2>/dev/null || echo 2)"

bold "4/4  Installing to $PREFIX"
cmake --install "$SRC/build" --prefix "$PREFIX" >/dev/null
if command -v update-desktop-database >/dev/null; then
  update-desktop-database "$PREFIX/share/applications" 2>/dev/null || true
fi

bold "Omaflash is installed. Open it from your app launcher, or run: omaflash"
case ":$PATH:" in
  *":$PREFIX/bin:"*) ;;
  *) warn "Note: $PREFIX/bin is not in your PATH. Add it, or run $PREFIX/bin/omaflash" ;;
esac
