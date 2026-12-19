#!/bin/sh
# Makes the Space Visualiser AppImage, with Dahlia (../Dahlia), the other libraries, and the
# textures and catalogues (../Space-Visualiser-Data-Files/Data Files) bundled:
#
#   Scripts/Package_AppImage.sh [--arch arm64|x64]
#
#   build-appimage-<arch>/SpaceVisualiser-<version>-<aarch64|x86_64>.AppImage
#
# It runs in the Ubuntu 24.04 build container (../Dahlia/packaging/appimage/container.sh, which
# needs podman or docker) so the AppImage runs on distributions as old as that. On an ARM64 machine
# --arch x64 cross-compiles, as cmake.sh --arch x64 does, and runs the x64 linuxdeploy under qemu
# (qemu-user-binfmt on the host).
set -eu
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
DAHLIA="$(cd "$ROOT/../Dahlia" 2>/dev/null && pwd)" || {
    echo "Dahlia's working copy is needed next to Space-Visualiser (../Dahlia)" >&2; exit 1; }
DATA="$ROOT/../Space-Visualiser-Data-Files/Data Files"
[ -d "$DATA/Textures" ] && [ -d "$DATA/Catalogues" ] || {
    echo "The data is needed next to Space-Visualiser (../Space-Visualiser-Data-Files/Data Files)" >&2; exit 1; }

# Into the build container, unless already in it
if [ ! -f /run/.containerenv ] && [ ! -f /.dockerenv ]; then
    exec "$DAHLIA/packaging/appimage/container.sh" "$ROOT/Scripts/Package_AppImage.sh" "$@"
fi

ARCH=
while [ $# -gt 0 ]; do
    case "$1" in
        --arch) ARCH=$2; shift 2 ;;
        -h | --help) sed -n '2,12p' "$0"; exit 0 ;;
        *) echo "Package_AppImage.sh: unknown option $1 (see --help)" >&2; exit 1 ;;
    esac
done
case "$(uname -m)" in
    aarch64) HOST_ARCH=arm64 ;;
    *) HOST_ARCH=x64 ;;
esac
ARCH=${ARCH:-$HOST_ARCH}
case "$ARCH" in
    arm64) APPIMAGE_ARCH=aarch64 ;;
    x64) APPIMAGE_ARCH=x86_64 ;;
    *) echo "Package_AppImage.sh: unknown architecture '$ARCH' (use arm64 or x64)" >&2; exit 1 ;;
esac
VERSION=$(sed -n 's/^project(SpaceVisualiser VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")
OUT="$ROOT/build-appimage-$ARCH"
APPDIR="$OUT/AppDir"
mkdir -p "$OUT"

# ---- Dahlia ---------------------------------------------------------------------------------------
"$DAHLIA/packaging/appimage/build-dahlia.sh" --arch "$ARCH" --build "$OUT/dahlia-build" --prefix "$OUT/dahlia"

# ---- Space Visualiser, with the data --------------------------------------------------------------
# No C++ modules: without this the container's CMake (3.28) scans for them with clang-scan-deps,
# which Ubuntu 24.04's clang package lacks
DAHLIA_INSTALL_DIR="$OUT/dahlia" "$ROOT/cmake.sh" --arch "$ARCH" -S "$ROOT" -B "$OUT/build" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr -DSV_BUILD_TESTS=OFF \
    -DCMAKE_CXX_SCAN_FOR_MODULES=OFF \
    "-DSV_DAHLIA_INSTALL_DIR=$OUT/dahlia" \
    "-DSV_DATA_DIR=$DATA/Textures" "-DSV_CATALOGUE_DIR=$DATA/Catalogues" -DSV_PACKAGE_DATA=ON
"$ROOT/cmake.sh" --build "$OUT/build" ${JOBS:+-j "$JOBS"}

rm -rf "$APPDIR"
DESTDIR="$APPDIR" cmake --install "$OUT/build" --strip
"$DAHLIA/packaging/appimage/install-dahlia-runtime.sh" "$OUT/dahlia-build" "$APPDIR"
"$DAHLIA/packaging/appimage/prepare-appdir.sh" "$APPDIR" space-visualiser space-visualiser io.github.kingfishera.SpaceVisualiser

# ---- AppImage -------------------------------------------------------------------------------------
TOOLS="$OUT/tools"
"$DAHLIA/packaging/appimage/fetch-tools.sh" --arch "$ARCH" "$TOOLS"
cd "$OUT"
# The binary was stripped by cmake --install --strip (LLVM's strip, which reads x64 binaries);
# linuxdeploy's strip is the host's. The Vulkan loader must be the host's, which matches its drivers.
env PATH="$TOOLS:$PATH" NO_STRIP=1 ARCH="$APPIMAGE_ARCH" LD_LIBRARY_PATH="$APPDIR/usr/lib" \
    LDAI_OUTPUT="SpaceVisualiser-$VERSION-$APPIMAGE_ARCH.AppImage" \
    "$TOOLS/linuxdeploy-$APPIMAGE_ARCH.AppImage" --appdir "$APPDIR" \
        --executable "$APPDIR/usr/bin/SV" \
        --desktop-file "$APPDIR/usr/share/applications/io.github.kingfishera.SpaceVisualiser.desktop" \
        --icon-file "$APPDIR/usr/share/icons/hicolor/512x512/apps/io.github.kingfishera.SpaceVisualiser.png" \
        --exclude-library 'libvulkan.so*' \
        --output appimage
echo "Made $OUT/SpaceVisualiser-$VERSION-$APPIMAGE_ARCH.AppImage"
