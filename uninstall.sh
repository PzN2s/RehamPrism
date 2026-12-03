#!/bin/sh
# RehamPrism uninstaller for Linux.
# Removes the binary, desktop entry, icon, and optionally user data.

set -eu

MODE="auto"
PREFIX=""
PURGE=0
ASSUME_YES=0

usage() {
  cat <<EOF
RehamPrism uninstaller

Usage: ./uninstall.sh [options]

Options:
  --user           Only check ~/.local
  --system         Only check /usr/local and /usr
  --prefix PATH    Check a custom prefix
  --purge          Also remove settings and cached thumbnails
  --yes, -y        Skip the confirmation question
  --help, -h       Show this help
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
    --purge)
      PURGE=1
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

SUDO=""
if [ "$(id -u)" -ne 0 ]; then
  if command -v sudo >/dev/null 2>&1; then
    SUDO="sudo"
  fi
fi

PREFIXES=""
add_prefix() {
  case " $PREFIXES " in
    *" $1 "*) ;;
    *) PREFIXES="$PREFIXES $1" ;;
  esac
}

if [ -n "$PREFIX" ]; then
  add_prefix "$PREFIX"
elif [ "$MODE" = "user" ]; then
  add_prefix "$HOME/.local"
elif [ "$MODE" = "system" ]; then
  add_prefix "/usr/local"
  add_prefix "/usr"
else
  add_prefix "/usr/local"
  add_prefix "/usr"
  add_prefix "$HOME/.local"
fi

FOUND=0
FILES=""

for prefix in $PREFIXES; do
  for file in \
    "$prefix/bin/rehamprism" \
    "$prefix/share/applications/dev.reham.prism.desktop" \
    "$prefix/share/applications/rehamprism.desktop" \
    "$prefix/share/pixmaps/rehamprism.png"; do
    if [ -e "$file" ] || [ -L "$file" ]; then
      FILES="$FILES
$file"
      FOUND=1
    fi
  done
done

nix_cmd() {
  nix --extra-experimental-features "nix-command flakes" "$@"
}

NIX_FOUND=0
NIX_ENTRY=""
if command -v nix >/dev/null 2>&1; then
  PROFILE_TEXT="$(nix_cmd profile list 2>/dev/null |
    sed 's/\x1b\[[0-9;]*m//g' || true)"
  if printf '%s\n' "$PROFILE_TEXT" | grep -qi "rehamprism"; then
    NIX_FOUND=1
    NIX_ENTRY="$(printf '%s\n' "$PROFILE_TEXT" |
      awk '/^Name:/ { print $2 }' | grep -i 'rehamprism' | head -n 1 || true)"
  fi
fi

DATA_FOUND=0
if [ -d "$HOME/.config/rehamprism" ] || [ -d "$HOME/.cache/rehamprism" ]; then
  DATA_FOUND=1
fi

echo "RehamPrism uninstaller"
echo "----------------------"

if [ "$FOUND" -eq 0 ] && [ "$NIX_FOUND" -eq 0 ] && [ "$DATA_FOUND" -eq 0 ]; then
  echo "RehamPrism was not found in the checked locations."
  exit 0
fi

if [ "$FOUND" -eq 1 ]; then
  echo "These files will be removed:"
  printf '%s\n' "$FILES" | sed '/^$/d; s/^/  /'
fi
if [ "$NIX_FOUND" -eq 1 ]; then
  echo "Nix profile entry: ${NIX_ENTRY:-rehamprism}"
fi
if [ "$PURGE" -eq 1 ] && [ "$DATA_FOUND" -eq 1 ]; then
  echo "User data will be removed:"
  echo "  $HOME/.config/rehamprism"
  echo "  $HOME/.cache/rehamprism"
fi
echo

if [ "$ASSUME_YES" -eq 0 ]; then
  printf "Are you sure you want to uninstall RehamPrism? [y/N] "
  read -r reply || reply=""
  case "$reply" in
    y|Y|yes|YES|Yes) ;;
    *)
      echo "Uninstall cancelled."
      exit 0
      ;;
  esac
fi

remove_path() {
  file="$1"
  if [ ! -e "$file" ] && [ ! -L "$file" ]; then
    return 0
  fi
  dir="$(dirname "$file")"
  if [ -w "$dir" ]; then
    rm -f "$file"
  elif [ -n "$SUDO" ]; then
    $SUDO rm -f "$file"
  else
    echo "Error: cannot remove $file without root or sudo."
    return 1
  fi
}

if [ -n "$FILES" ]; then
  while IFS= read -r file; do
    [ -n "$file" ] || continue
    remove_path "$file"
  done <<EOF
$FILES
EOF
fi

if [ "$NIX_FOUND" -eq 1 ]; then
  NIX_REMOVE="${NIX_ENTRY:-rehamprism}"
  if ! nix_cmd profile remove "$NIX_REMOVE"; then
    echo "Warning: could not remove the Nix profile entry."
    echo "Run: nix profile remove $NIX_REMOVE"
  fi
fi

if command -v update-desktop-database >/dev/null 2>&1; then
  for prefix in $PREFIXES; do
    if [ -d "$prefix/share/applications" ]; then
      if [ -z "$SUDO" ] || [ "$(id -u)" -eq 0 ]; then
        update-desktop-database "$prefix/share/applications" \
          >/dev/null 2>&1 || true
      else
        $SUDO update-desktop-database "$prefix/share/applications" \
          >/dev/null 2>&1 || true
      fi
    fi
  done
fi

if [ "$PURGE" -eq 1 ]; then
  remove_data=1
elif [ "$DATA_FOUND" -eq 1 ]; then
  printf "Remove settings and cached thumbnails too? [y/N] "
  read -r reply || reply=""
  case "$reply" in
    y|Y|yes|YES|Yes) remove_data=1 ;;
    *) remove_data=0 ;;
  esac
else
  remove_data=0
fi

if [ "$remove_data" -eq 1 ]; then
  rm -rf "$HOME/.config/rehamprism"
  rm -rf "$HOME/.cache/rehamprism"
  rm -f /tmp/rehamprism-wp.log
  echo "User data removed."
fi

echo
echo "RehamPrism has been uninstalled."
