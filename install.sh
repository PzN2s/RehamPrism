#!/bin/sh
# RehamPrism installer for Linux.
# Builds the app from source and installs the binary, desktop entry, and icon.

set -eu

SCRIPT_PATH="$0"
case "$SCRIPT_PATH" in
  */*) ;;
  *) SCRIPT_PATH="$(command -v "$SCRIPT_PATH" 2>/dev/null || printf '%s' "$SCRIPT_PATH")" ;;
esac
SRC_DIR="$(cd "$(dirname "$SCRIPT_PATH")" && pwd)"

MODE="system"
PREFIX=""
SKIP_DEPS=0
ASSUME_YES=0
BUILD_DIR=""

cleanup_build_dir() {
  if [ -n "$BUILD_DIR" ] && [ -d "$BUILD_DIR" ]; then
    rm -rf "$BUILD_DIR"
  fi
}
trap cleanup_build_dir EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

usage() {
  cat <<EOF
RehamPrism installer

Usage: ./install.sh [options]

Options:
  --user           Install for the current user in ~/.local
  --system         Install system-wide in /usr/local (default)
  --prefix PATH    Install to a custom prefix
  --skip-deps      Do not install system packages
  --yes, -y        Skip the confirmation question
  --help, -h       Show this help

Examples:
  ./install.sh
  ./install.sh --user
  ./install.sh --system --prefix /opt/rehamprism
EOF
}

while [ $# -gt 0 ]; do
  case "$1" in
    --user)
      MODE="user"
      ;;
    --system)
      MODE="system"
      ;;
    --prefix)
      shift
      if [ $# -eq 0 ]; then
        echo "Error: --prefix needs a path."
        exit 1
      fi
      PREFIX="$1"
      ;;
    --prefix=*)
      PREFIX="${1#*=}"
      ;;
    --skip-deps)
      SKIP_DEPS=1
      ;;
    --yes|-y)
      ASSUME_YES=1
      ;;
    --help|-h)
      usage
      exit 0
      ;;
    *)
      echo "Error: unknown option: $1"
      usage
      exit 1
      ;;
  esac
  shift
done

if [ "$MODE" = "user" ]; then
  [ -n "$PREFIX" ] || PREFIX="$HOME/.local"
else
  [ -n "$PREFIX" ] || PREFIX="/usr/local"
fi

BINDIR="$PREFIX/bin"
APPDIR="$PREFIX/share/applications"
ICONDIR="$PREFIX/share/pixmaps"

# Used for system-wide package installation.
SUDO_PM=""
if [ "$(id -u)" -ne 0 ] && command -v sudo >/dev/null 2>&1; then
  SUDO_PM="sudo"
fi

# Used for copying files into the install prefix.
SUDO=""
if [ "$MODE" = "system" ] && [ "$(id -u)" -ne 0 ]; then
  if [ -n "$SUDO_PM" ]; then
    SUDO="$SUDO_PM"
  else
    echo "Error: system install needs root or sudo. Try: ./install.sh --user"
    exit 1
  fi
fi

echo "RehamPrism installer"
echo "--------------------"
echo "Source:  $SRC_DIR"
echo "Prefix:  $PREFIX"
echo "Mode:    $MODE"
echo

if [ "$ASSUME_YES" -eq 0 ]; then
  printf "Are you sure you want to install RehamPrism? [y/N] "
  read -r reply || reply=""
  case "$reply" in
    y|Y|yes|YES|Yes) ;;
    *)
      echo "Installation cancelled."
      exit 0
      ;;
  esac
fi

# Authenticate sudo once, up front. Pressing Ctrl+C at a fingerprint prompt
# (to fall back to the password) also sends SIGINT to this script. Without
# this guard the INT trap would run later and silently stop the install.
if [ -n "$SUDO_PM" ] && { [ "$MODE" = "system" ] || [ "$SKIP_DEPS" -eq 0 ]; }; then
  trap ':' INT
  if ! $SUDO_PM -v; then
    echo "Error: sudo authentication failed or was cancelled."
    exit 1
  fi
  trap 'exit 130' INT
fi

PM=""
if command -v apt-get >/dev/null 2>&1; then
  PM="apt"
elif command -v dnf >/dev/null 2>&1; then
  PM="dnf"
elif command -v pacman >/dev/null 2>&1; then
  PM="pacman"
elif command -v zypper >/dev/null 2>&1; then
  PM="zypper"
elif command -v apk >/dev/null 2>&1; then
  PM="apk"
elif command -v xbps-install >/dev/null 2>&1; then
  PM="xbps"
elif command -v eopkg >/dev/null 2>&1; then
  PM="eopkg"
elif command -v emerge >/dev/null 2>&1; then
  PM="emerge"
fi

IS_NIXOS=0
if [ -e /etc/NIXOS ] || command -v nixos-version >/dev/null 2>&1; then
  IS_NIXOS=1
fi

can_install_pkgs() {
  [ "$(id -u)" -eq 0 ] || [ -n "$SUDO_PM" ]
}

pm_install() {
  case "$PM" in
    apt)
      $SUDO_PM apt-get install -y "$@"
      ;;
    dnf)
      $SUDO_PM dnf install -y "$@"
      ;;
    pacman)
      $SUDO_PM pacman -S --needed --noconfirm "$@"
      ;;
    zypper)
      $SUDO_PM zypper --non-interactive install "$@"
      ;;
    apk)
      $SUDO_PM apk add "$@"
      ;;
    xbps)
      # xbps-install fails with "already installed" for present packages,
      # so only ask for the ones that are missing.
      xbps_want=""
      for xbps_pkg in "$@"; do
        xbps-query "$xbps_pkg" >/dev/null 2>&1 ||
          xbps_want="$xbps_want $xbps_pkg"
      done
      [ -n "$xbps_want" ] || return 0
      # shellcheck disable=SC2086
      $SUDO_PM xbps-install -Sy $xbps_want
      ;;
    eopkg)
      $SUDO_PM eopkg install -y "$@"
      ;;
    emerge)
      $SUDO_PM emerge --ask=n "$@"
      ;;
    *)
      return 1
      ;;
  esac
}

deps_ok() {
  command -v cc >/dev/null 2>&1 || command -v gcc >/dev/null 2>&1 || return 1
  command -v pkg-config >/dev/null 2>&1 || return 1
  pkg-config --exists gtk4 || return 1
  return 0
}

# Print image formats that GdkPixbuf cannot load right now.
# Ask GdkPixbuf first: newer versions can use glycin loaders that do not
# appear in the classic loader cache.
missing_formats() {
  if command -v pkg-config >/dev/null 2>&1 &&
     pkg-config --exists gdk-pixbuf-2.0; then
    if command -v cc >/dev/null 2>&1; then
      cc_bin="cc"
    elif command -v gcc >/dev/null 2>&1; then
      cc_bin="gcc"
    else
      cc_bin=""
    fi
    if [ -n "$cc_bin" ]; then
      probe_dir="$(mktemp -d "${TMPDIR:-/tmp}/rehamprism-fmt.XXXXXX" 2>/dev/null || true)"
      if [ -n "$probe_dir" ]; then
        cat > "$probe_dir/probe.c" <<'PROBE'
#include <gdk-pixbuf/gdk-pixbuf.h>
int main(void) {
  const char *want[] = {"webp", "avif", "heif", "jxl", "svg", NULL};
  int found[5] = {0, 0, 0, 0, 0};
  GSList *formats = gdk_pixbuf_get_formats();
  for (GSList *l = formats; l; l = l->next) {
    GdkPixbufFormat *format = l->data;
    gchar **exts = gdk_pixbuf_format_get_extensions(format);
    for (gchar **e = exts; *e; e++) {
      for (int i = 0; want[i]; i++) {
        if (g_ascii_strcasecmp(*e, want[i]) == 0)
          found[i] = 1;
      }
    }
    g_strfreev(exts);
  }
  g_slist_free(formats);
  for (int i = 0; want[i]; i++) {
    if (!found[i])
      g_print("%s\n", want[i]);
  }
  return 0;
}
PROBE
        # shellcheck disable=SC2046,SC2086
        if "$cc_bin" "$probe_dir/probe.c" -o "$probe_dir/probe" \
            $(pkg-config --cflags --libs gdk-pixbuf-2.0) 2>/dev/null; then
          "$probe_dir/probe"
          rm -rf "$probe_dir"
          return 0
        fi
        rm -rf "$probe_dir"
      fi
    fi
  fi

  # Fallback: read the classic loader cache directly.
  cache="${GDK_PIXBUF_MODULE_FILE:-}"
  if [ -z "$cache" ] || [ ! -f "$cache" ]; then
    if command -v pkg-config >/dev/null 2>&1; then
      cache="$(pkg-config --variable=gdk_pixbuf_cache_file gdk-pixbuf-2.0 2>/dev/null || true)"
    fi
  fi
  if [ -z "$cache" ] || [ ! -f "$cache" ]; then
    for f in /usr/lib/*/gdk-pixbuf-2.0/*/loaders.cache \
             /usr/lib/gdk-pixbuf-2.0/*/loaders.cache \
             /usr/local/lib/*/gdk-pixbuf-2.0/*/loaders.cache; do
      if [ -f "$f" ]; then
        cache="$f"
        break
      fi
    done
  fi
  if [ -z "$cache" ] || [ ! -f "$cache" ]; then
    # If we can't find the cache, assume all formats might be missing
    printf 'webp\navif\nheif\njxl\nsvg\n'
    return 0
  fi
  for fmt in webp avif heif jxl svg; do
    if [ "$fmt" = "heif" ]; then
      grep -qiE '"(heif|heic)"' "$cache" || printf 'heif\n'
    else
      grep -qi "\"$fmt\"" "$cache" || printf '%s\n' "$fmt"
    fi
  done
}

runtime_deps_ok() {
  command -v ffmpeg >/dev/null 2>&1 || return 1
  command -v pkill >/dev/null 2>&1 || return 1
  # Check if all required image formats are available
  missing="$(missing_formats)"
  [ -z "$missing" ] || return 1
  return 0
}

# Install ffmpeg, procps, and the optional GdkPixbuf format loaders.
install_runtime_packages() {
  echo "Installing runtime dependencies with $PM."
  case "$PM" in
    apt)
      $SUDO_PM apt-get update || true
      pm_install ffmpeg procps || true
      for pkg in \
        librsvg2-common webp-pixbuf-loader libavif-gdk-pixbuf \
        libheif-gdk-pixbuf libjxl-gdk-pixbuf \
        glycin-loaders libheif-plugin-libde265; do
        pm_install "$pkg" >/dev/null 2>&1 || true
      done
      ;;
    dnf)
      pm_install ffmpeg-free procps-ng ||
        pm_install ffmpeg procps-ng || true
      for pkg in \
        librsvg2 webp-pixbuf-loader glycin-loaders \
        libavif libheif libjxl \
        libavif-gdk-pixbuf libheif-gdk-pixbuf libjxl-gdk-pixbuf; do
        pm_install "$pkg" >/dev/null 2>&1 || true
      done
      ;;
    pacman)
      pm_install ffmpeg procps-ng || true
      for pkg in librsvg webp-pixbuf-loader glycin-loaders libavif libheif libjxl; do
        pm_install "$pkg" >/dev/null 2>&1 || true
      done
      ;;
    zypper)
      pm_install ffmpeg procps || true
      for pkg in \
        librsvg-2-2 webp-pixbuf-loader glycin-loaders \
        gdk-pixbuf-loader-libavif gdk-pixbuf-loader-libheif \
        gdk-pixbuf-loader-jxl; do
        pm_install "$pkg" >/dev/null 2>&1 || true
      done
      ;;
    apk)
      pm_install ffmpeg procps || true
      for pkg in librsvg webp-pixbuf-loader libavif libheif libjxl; do
        pm_install "$pkg" >/dev/null 2>&1 || true
      done
      ;;
    xbps)
      pm_install ffmpeg procps-ng || true
      # Void splits the HEIF and JXL pixbuf loaders into subpackages.
      for pkg in \
        librsvg webp-pixbuf-loader glycin-loaders libavif libheif libjxl \
        libheif-pixbuf-loader libjxl-plugins; do
        pm_install "$pkg" >/dev/null 2>&1 || true
      done
      ;;
    eopkg)
      pm_install ffmpeg procps-ng || true
      for pkg in librsvg webp-pixbuf-loader glycin-loaders libavif libheif libjxl; do
        pm_install "$pkg" >/dev/null 2>&1 || true
      done
      ;;
    emerge)
      pm_install ffmpeg sys-process/procps || true
      for pkg in \
        gnome-base/librsvg media-libs/webp-pixbuf-loader \
        media-libs/libavif media-libs/libheif media-libs/libjxl; do
        pm_install "$pkg" >/dev/null 2>&1 || true
      done
      ;;
  esac

  query=""
  if command -v pkg-config >/dev/null 2>&1; then
    query="$(pkg-config --variable=gdk_pixbuf_query_loaders gdk-pixbuf-2.0 2>/dev/null || true)"
  fi
  if [ -z "$query" ] || [ ! -x "$query" ]; then
    query="$(command -v gdk-pixbuf-query-loaders 2>/dev/null || true)"
  fi
  if [ -n "$query" ] && [ -x "$query" ]; then
    $SUDO_PM "$query" --update-cache >/dev/null 2>&1 || true
  fi
}

# Nix and NixOS use the flake instead of system packages.
# On NixOS always use Nix, even if a compiler happens to be in PATH.
# Only use Nix if explicitly on NixOS or if no system package manager is available.
if command -v nix >/dev/null 2>&1 &&
   { [ "$IS_NIXOS" -eq 1 ] || [ -z "$PM" ]; }; then
  echo "Nix detected. Installing with nix profile."
  if ! nix --extra-experimental-features "nix-command flakes" \
      profile install "$SRC_DIR"; then
    echo "A profile entry may already exist. Trying to upgrade it."
    PROFILE_TEXT="$(nix --extra-experimental-features "nix-command flakes" \
      profile list 2>/dev/null | sed 's/\x1b\[[0-9;]*m//g' || true)"
    NIX_NAME="$(printf '%s\n' "$PROFILE_TEXT" |
      awk '/^Name:/ { print $2 }' | grep -i 'rehamprism' | head -n 1 || true)"
    [ -n "$NIX_NAME" ] || NIX_NAME="rehamprism"
    if ! nix --extra-experimental-features "nix-command flakes" \
        profile upgrade "$NIX_NAME"; then
      echo "Error: nix profile install failed."
      echo "Remove the old entry with: nix profile remove $NIX_NAME"
      exit 1
    fi
  fi

  # Prefer the binary from the profile we just installed into.
  INSTALLED_BIN="$HOME/.nix-profile/bin/rehamprism"
  if [ ! -x "$INSTALLED_BIN" ] && command -v rehamprism >/dev/null 2>&1; then
    INSTALLED_BIN="$(command -v rehamprism)"
  fi

  USER_APPDIR="$HOME/.local/share/applications"
  USER_ICONDIR="$HOME/.local/share/pixmaps"
  install -d "$USER_APPDIR" "$USER_ICONDIR"
  sed "s|^Exec=.*|Exec=$INSTALLED_BIN|" "$SRC_DIR/dev.reham.prism.desktop" \
    > "$USER_APPDIR/dev.reham.prism.desktop"
  install -m644 "$SRC_DIR/rehamprism.png" "$USER_ICONDIR/rehamprism.png"

  if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database "$USER_APPDIR" >/dev/null 2>&1 || true
  fi
  if command -v gtk-update-icon-cache >/dev/null 2>&1; then
    gtk-update-icon-cache -f -t "$HOME/.local/share/icons/hicolor" \
      >/dev/null 2>&1 || true
  fi

  echo
  echo "RehamPrism installed with nix profile."
  echo "Binary: $INSTALLED_BIN"
  exit 0
fi

if ! deps_ok; then
  if [ "$SKIP_DEPS" -eq 1 ]; then
    echo "Error: build dependencies are missing and --skip-deps was used."
    echo "Install a C compiler, pkg-config, and the GTK4 development files."
    exit 1
  fi
  if [ -z "$PM" ]; then
    echo "Error: could not detect a supported package manager."
    echo "Install a C compiler, pkg-config, and the GTK4 development files,"
    echo "then run this script again with --skip-deps."
    exit 1
  fi
  if ! can_install_pkgs; then
    echo "Error: installing packages needs root or sudo."
    echo "Run the script as root, install sudo, or use --skip-deps."
    exit 1
  fi

  echo "Installing build dependencies with $PM."
  case "$PM" in
    apt)
      $SUDO_PM apt-get update
      pm_install build-essential pkg-config libgtk-4-dev
      pm_install libgtk4-layer-shell-dev >/dev/null 2>&1 || true
      ;;
    dnf)
      pm_install gcc pkgconf-pkg-config gtk4-devel
      pm_install gtk4-layer-shell-devel >/dev/null 2>&1 || true
      ;;
    pacman)
      pm_install base-devel gtk4
      pm_install gtk4-layer-shell >/dev/null 2>&1 || true
      ;;
    zypper)
      pm_install gcc pkg-config gtk4-devel
      pm_install gtk4-layer-shell-devel >/dev/null 2>&1 || true
      ;;
    apk)
      pm_install build-base pkgconf gtk4.0-dev
      pm_install gtk4-layer-shell-dev >/dev/null 2>&1 || true
      ;;
    xbps)
      pm_install base-devel pkg-config gtk4-devel
      pm_install gtk4-layer-shell-devel >/dev/null 2>&1 || true
      ;;
    eopkg)
      $SUDO_PM eopkg install -c system.devel || true
      pm_install gcc pkg-config gtk4-devel ||
        pm_install gcc pkg-config libgtk-4-devel || true
      pm_install gtk4-layer-shell-devel >/dev/null 2>&1 || true
      ;;
    emerge)
      pm_install virtual/pkgconfig gui-libs/gtk:4
      pm_install gui-libs/gtk4-layer-shell >/dev/null 2>&1 || true
      ;;
  esac
fi

if ! deps_ok; then
  echo "Error: dependencies are still missing after installation."
  echo "Install a C compiler, pkg-config, and the GTK4 development files."
  exit 1
fi

# Install runtime packages: ffmpeg, procps, and image format loaders.
if [ "$SKIP_DEPS" -eq 0 ] && [ -n "$PM" ] && ! runtime_deps_ok; then
  if can_install_pkgs; then
    install_runtime_packages
  else
    echo "Note: runtime packages are missing, but sudo is not available."
    echo "Install ffmpeg, procps, and the GdkPixbuf format loaders manually."
  fi
fi

# Try to provide at least one wallpaper backend when none is present.
if ! command -v awww >/dev/null 2>&1 &&
   ! command -v swww >/dev/null 2>&1 &&
   ! command -v hyprpaper >/dev/null 2>&1 &&
   ! command -v swaybg >/dev/null 2>&1 &&
   ! command -v mpvpaper >/dev/null 2>&1 &&
   [ -n "$PM" ] && [ "$SKIP_DEPS" -eq 0 ] && can_install_pkgs; then
  echo "No wallpaper backend found. Trying to install one."
  for pkg in awww swww hyprpaper swaybg mpvpaper; do
    if pm_install "$pkg" >/dev/null 2>&1; then
      echo "Installed wallpaper backend: $pkg"
      break
    fi
  done
fi

echo "Building RehamPrism."
BUILD_DIR="$(mktemp -d "${TMPDIR:-/tmp}/rehamprism-build.XXXXXX")"

if [ -n "${CC:-}" ]; then
  CC_BIN="$CC"
elif command -v cc >/dev/null 2>&1; then
  CC_BIN="cc"
else
  CC_BIN="gcc"
fi

CFLAGS="-O2 -Wall -Wextra"
GTK_FLAGS="$(pkg-config --cflags --libs gtk4)"
LAYER_FLAGS=""
LAYER_LIBS=""
if pkg-config --exists gtk4-layer-shell-0; then
  LAYER_FLAGS="-DHAVE_LAYER_SHELL $(pkg-config --cflags gtk4-layer-shell-0)"
  LAYER_LIBS="$(pkg-config --libs gtk4-layer-shell-0)"
fi

# shellcheck disable=SC2086
"$CC_BIN" $CFLAGS $LAYER_FLAGS "$SRC_DIR/rehamprism.c" \
  -o "$BUILD_DIR/rehamprism" $GTK_FLAGS $LAYER_LIBS -lm

if [ ! -x "$BUILD_DIR/rehamprism" ]; then
  echo "Error: build failed."
  exit 1
fi

echo "Installing files."
$SUDO install -d "$BINDIR" "$APPDIR" "$ICONDIR"
$SUDO install -m755 "$BUILD_DIR/rehamprism" "$BINDIR/rehamprism"
sed "s|^Exec=.*|Exec=$BINDIR/rehamprism|" "$SRC_DIR/dev.reham.prism.desktop" \
  > "$BUILD_DIR/dev.reham.prism.desktop"
$SUDO install -m644 "$BUILD_DIR/dev.reham.prism.desktop" \
  "$APPDIR/dev.reham.prism.desktop"
$SUDO install -m644 "$SRC_DIR/rehamprism.png" "$ICONDIR/rehamprism.png"

if command -v update-desktop-database >/dev/null 2>&1; then
  $SUDO update-desktop-database "$APPDIR" >/dev/null 2>&1 || true
fi
if command -v gtk-update-icon-cache >/dev/null 2>&1; then
  $SUDO gtk-update-icon-cache -f -t "$PREFIX/share/icons/hicolor" \
    >/dev/null 2>&1 || true
fi

echo
echo "RehamPrism installed."
echo "Binary: $BINDIR/rehamprism"
echo "Desktop entry: $APPDIR/dev.reham.prism.desktop"

case ":$PATH:" in
  *":$BINDIR:"*)
    ;;
  *)
    echo "Note: add $BINDIR to your PATH to run rehamprism from a terminal."
    ;;
esac

if ! command -v ffmpeg >/dev/null 2>&1; then
  echo "Note: ffmpeg is missing. Video wallpapers, GIF thumbnails, and"
  echo "video color extraction need ffmpeg."
fi
if ! command -v pkill >/dev/null 2>&1; then
  echo "Note: pkill is missing (procps). Theme reload may not work."
fi

MISSING_FORMATS="$(missing_formats | tr '\n' ' ' | sed 's/ *$//')"
if [ -n "$MISSING_FORMATS" ]; then
  echo "Note: missing image format support: $MISSING_FORMATS"
  case " $MISSING_FORMATS " in
    *" heif "* | *" jxl "*)
      if [ "$PM" = "xbps" ]; then
        echo "On Void Linux: xbps-install -Sy libheif-pixbuf-loader libjxl-plugins"
      fi
      ;;
  esac
  echo "Install the matching GdkPixbuf loader packages for your distro."
else
  echo "Image formats: webp, avif, heif, jxl, svg are available."
fi

if ! command -v awww >/dev/null 2>&1 &&
   ! command -v swww >/dev/null 2>&1 &&
   ! command -v hyprpaper >/dev/null 2>&1 &&
   ! command -v swaybg >/dev/null 2>&1 &&
   ! command -v mpvpaper >/dev/null 2>&1; then
  echo "Note: no wallpaper backend is installed."
  echo "Install awww, swww, hyprpaper, swaybg, or mpvpaper to apply wallpapers."
fi
