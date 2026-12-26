#!/bin/sh
# Builds the Space Visualiser Flatpak (packaging/flatpak/io.github.kingfishera.SpaceVisualiser.yml)
# from the working copies of Space-Visualiser, Dahlia (../Dahlia) and the data
# (../Space-Visualiser-Data-Files), and makes a single-file bundle:
#
#   Scripts/Build_Flatpak.sh [--arch arm64|x64] [--install]
#
#   build-flatpak/SpaceVisualiser-<version>-<aarch64|x86_64>.flatpak
#                                       flatpak install --user <file>; it pulls the freedesktop
#                                       runtime from Flathub
#
# --install also installs the build for this user (flatpak run io.github.kingfishera.SpaceVisualiser).
# Needs flatpak and flatpak-builder. The runtime, SDK and LLVM extension are installed from Flathub
# (added as a user remote if missing). On an ARM64 machine --arch x64 builds everything under qemu
# (qemu-user-binfmt): slow, use an x86_64 machine for that where possible.
set -eu
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
APP_ID=io.github.kingfishera.SpaceVisualiser
MANIFEST="$ROOT/packaging/flatpak/$APP_ID.yml"
OUT="$ROOT/build-flatpak"

ARCH= INSTALL=
while [ $# -gt 0 ]; do
    case "$1" in
        --arch) ARCH=$2; shift 2 ;;
        --install) INSTALL=--install; shift ;;
        -h | --help) sed -n '2,15p' "$0"; exit 0 ;;
        *) echo "Build_Flatpak.sh: unknown option $1 (see --help)" >&2; exit 1 ;;
    esac
done
case "${ARCH:-$(uname -m)}" in
    arm64 | aarch64) FLATPAK_ARCH=aarch64 ;;
    x64 | x86_64 | amd64) FLATPAK_ARCH=x86_64 ;;
    *) echo "Build_Flatpak.sh: unknown architecture '$ARCH' (use arm64 or x64)" >&2; exit 1 ;;
esac
for tool in flatpak flatpak-builder; do
    command -v "$tool" >/dev/null || { echo "$tool is needed: sudo apt install flatpak flatpak-builder" >&2; exit 1; }
done
[ -f "$ROOT/../Dahlia/packaging/flatpak/dahlia.yml" ] || {
    echo "Dahlia's working copy is needed next to Space-Visualiser (../Dahlia)" >&2; exit 1; }
for folder in Textures Catalogues; do
    [ -n "$(find "$ROOT/../Space-Visualiser-Data-Files/Data Files/$folder/" -type f \
            ! -name .DS_Store ! -name '._*' ! -name Thumbs.db ! -name desktop.ini 2>/dev/null | head -n 1)" ] || {
        echo "The data is needed next to Space-Visualiser (../Space-Visualiser-Data-Files/Data Files):" \
             "$folder is missing or empty" >&2; exit 1; }
done
VERSION=$(sed -n 's/^project(SpaceVisualiser VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")
mkdir -p "$OUT"

flatpak remote-add --user --if-not-exists flathub https://dl.flathub.org/repo/flathub.flatpakrepo
flatpak-builder --user --arch="$FLATPAK_ARCH" --force-clean --install-deps-from=flathub \
    --state-dir="$OUT/state" --repo="$OUT/repo" $INSTALL \
    "$OUT/build-$FLATPAK_ARCH" "$MANIFEST"
flatpak build-bundle --arch="$FLATPAK_ARCH" \
    --runtime-repo=https://dl.flathub.org/repo/flathub.flatpakrepo \
    "$OUT/repo" "$OUT/SpaceVisualiser-$VERSION-$FLATPAK_ARCH.flatpak" "$APP_ID"
echo "Made $OUT/SpaceVisualiser-$VERSION-$FLATPAK_ARCH.flatpak"
