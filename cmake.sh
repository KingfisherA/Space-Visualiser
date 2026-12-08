#!/bin/sh
# CMake wrapper for macOS (./cmake.ps1 on Windows); every argument is passed through to cmake.
#
# Space Visualiser builds against an installed Dahlia (cmake --install of Dahlia), found through
# DAHLIA_INSTALL_DIR: ../Dahlia/install unless it is already set.
export CMAKE_PREFIX_PATH=/opt/homebrew/opt/lapack

if [ -z "$DAHLIA_INSTALL_DIR" ]; then
    DAHLIA_INSTALL_DIR="$(cd "$(dirname "$0")/.." && pwd)/Dahlia/install"
fi
export DAHLIA_INSTALL_DIR

# Route compiles through ccache when it is installed; CMake reads these at configure time
if command -v ccache >/dev/null 2>&1; then
    export CMAKE_C_COMPILER_LAUNCHER=ccache
    export CMAKE_CXX_COMPILER_LAUNCHER=ccache
fi

exec cmake "$@"
