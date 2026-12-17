# Ubuntu Linux port: summary

How Space Visualiser was built and run on Ubuntu Linux (December 2026), following Dahlia's port
(Dahlia's `UbuntuPort.md`). Tested on Ubuntu 26.04.1 LTS, **ARM64** (aarch64), in a VMware Fusion
VM on a MacBook Pro.

## Toolchain and dependencies

The same as Dahlia's. Space Visualiser needed **no packages beyond Dahlia's**:

| Piece | How |
|---|---|
| Compiler | **Clang 21.1** with libstdc++, as Dahlia. Clang is enforced: see [Clang only](#clang-only) |
| Generator | Ninja 1.13, CMake 4.2 |
| Dahlia | The installed package in `../Dahlia/install` (Debug and Release side by side), found through `DAHLIA_INSTALL_DIR` / `SV_DAHLIA_INSTALL_DIR` as on macOS and Windows |
| Libraries | Ubuntu's glm and Boost.Filesystem, which Dahlia's package asks for (`find_dependency`), so they are the ones Dahlia was built with |
| Shaders | Ubuntu's `glslc` |
| Data | `../Space-Visualiser-Data-Files/Data Files/{Textures,Catalogues}`, given with `-DSV_DATA_DIR` and `-DSV_CATALOGUE_DIR` |

The fonts and icons are already generated in the repository, and the Python tools (catalogues,
textures, moons, spacecraft) aren't part of the build.

```sh
D="$PWD/../Space-Visualiser-Data-Files/Data Files"
./cmake.sh -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug \
  -DSV_DATA_DIR="$D/Textures" -DSV_CATALOGUE_DIR="$D/Catalogues"
./cmake.sh --build build
ctest --test-dir build --output-on-failure
./build/SV/SV [--opengl | --vulkan]
```

Unlike Windows, nothing is copied next to the executables. `SV` and `SVTests` find
`libDahliad.so` (Debug) or `libDahlia.so` (Release) through the `RUNPATH` that CMake gives them
(`../Dahlia/install/lib`).

## What was already in place

The code already had its Linux branches, and they work unchanged:

- `main.cpp`: the executable's folder is read from `/proc/self/exe`.
- `Application.cpp`: the settings folder is `$XDG_CONFIG_HOME/space-visualiser`, or
  `~/.config/space-visualiser`. Both `settings.ini` and `imgui.ini` were written there.
- `Persistence.cpp`: screenshots go to `$HOME/Pictures/Space Visualiser`, using `localtime_r`.
- The interface scale comes from GLFW's content scale. ImGui works in pixels on Linux, as on
  Windows.
- Software rendering: Dahlia's `GPUContext::IsSoftwareRenderer()` recognises llvmpipe and lavapipe
  here too. The atmospheres are then precomputed with single scattering only, and the console says
  so.

## Clang only

The same as Dahlia:

- **`cmake.sh`** (the macOS wrapper, now for Linux too) checks `uname -s`:
  - Darwin: it exports Homebrew's `CMAKE_PREFIX_PATH`, as before.
  - Linux: it exports `CC=clang CXX=clang++`.
  - Anything else: it exits with an error that points Windows users to `cmake.ps1`.

  `DAHLIA_INSTALL_DIR` and ccache are handled as before.
- **`CMakeLists.txt`**, before `project()`: on a Linux host without a toolchain file, it selects
  `clang`/`clang++` unless a compiler was given with `-D`. `CC`/`CXX` from the environment are
  ignored.
- **`CMakeLists.txt`**, after `project()`: the configure stops if the C or C++ compiler isn't Clang
  (Clang, AppleClang and clang-cl all count).

Tested on Linux:
- Plain `cmake` with `CC=gcc CXX=g++` gives Clang 21.
- `cmake.sh` gives Clang 21.
- `-DCMAKE_CXX_COMPILER=g++` is rejected with the error.
- The existing `./build` reconfigures unchanged.

The wrapper's macOS and other-system branches were checked by putting a fake `uname` on `PATH`.
They have not been run on a Mac.

## Source changes

- **`ApplicationInternal.hpp` (`FormatDate`)**: the date buffer is now 128 bytes instead of 64.
  GCC's `-Wformat-truncation` (with `-Wall`) worked from five full-width `long`s, about 110
  characters, and warned in each of the 6 translation units that include the header. Real dates
  are about 20 characters, and `snprintf` truncates safely anyway. This was the only warning
  GCC 15 found (it was tried before Clang was enforced); Clang found none.

## Documentation

- `README.md`:
  - a Linux section (packages, `cmake.sh`, the RPATH, software rendering);
  - requirements that say Clang only;
  - the `cmake.sh` description;
  - the repository layout.

## Verification

- Debug and Release (Clang 21) build with no warnings from Space Visualiser code (`-Wall -Wextra`).
  `SV` links `libDahliad.so` in Debug and `libDahlia.so` in Release, from `../Dahlia/install/lib`.
- `ctest` passes in Debug and Release: 40 tests, 0 failed.
- Results in the VM, with
  `SV_START=Earth SV_PAUSE=1 SV_DATE="2026-08-12 17:30" SV_SCREENSHOT=3`:

  | Run | Device | Load to screenshot | Result |
  |---|---|---|---|
  | `--opengl` (Wayland/EGL), Debug and Release | **SVGA3D** (VMware's GPU driver), OpenGL 4.3 Core, full-quality atmospheres | about 16 s Debug, 10 s Release | Earth with its atmosphere, night lights and aurora, the grid, stars and nebulae. Exits with 0 |
  | `--opengl` and `--vulkan` on X11/XWayland (`XDG_SESSION_TYPE=x11`, `WAYLAND_DISPLAY` unset; see Dahlia's `UbuntuPort.md`) | SVGA3D (GLX) / lavapipe | about 15 s / 13 s | The same. Exits with 0 |
  | `--opengl` with `LIBGL_ALWAYS_SOFTWARE=1` | llvmpipe, OpenGL 4.6 Core, single scattering | about 24 s | The same image, a little dimmer at the limb. Exits with 0 |
  | `--vulkan`, Debug and Release | llvmpipe (lavapipe), Vulkan 1.4, single scattering | about 15 to 24 s Debug, 12 s Release | The same image as llvmpipe OpenGL. Exits with 0. `VK_LAYER_KHRONOS_validation` was loaded (`VK_LOADER_DEBUG=layer`) and reported nothing, shutdown included |

  How the runs were made:
  - `HOME` pointed at a scratch folder, so nothing was written to the real `~/Pictures` or
    `~/.config`.
  - `SV_SCREENSHOT` doesn't quit the app. To test a normal shutdown, each run went through gdb
    with a breakpoint on `SV::Application::SaveScreenshot` that set `mIsRunning = false`, so the
    app shut down through `OnDestroy` after that frame.
  - The Release binary used for this was built with `-g -fstandalone-debug` added for gdb, with
    the same optimisation.
- Unlike the Windows VM, **OpenGL is hardware accelerated here**, because Ubuntu's Mesa has
  VMware's SVGA3D driver. Only Vulkan (lavapipe) and the forced llvmpipe runs take the
  software-rendering path.

## Debian packages

`cmake/SVPackaging.cmake` (included on Linux only) adds install rules and CPack, so a Release build
makes `.deb` packages with the standard `package` target:

```sh
./cmake.sh -B build-release -DCMAKE_BUILD_TYPE=Release
cmake --build build-release --target package      # or: cd build-release && cpack
sudo apt install ./build-release/space-visualiser_1.0.0-1_arm64.deb \
                 ./build-release/space-visualiser-data_1.0.0-1_all.deb   # and Dahlia's libdahlia
```

| Package | Size | Contents |
|---|---|---|
| `space-visualiser` | 2.2 MB | `/usr/bin/SV`, `space-visualiser.desktop` and the icon (PNG and SVG, in `hicolor`) |
| `space-visualiser-data` (`all`) | 54 MB | `SV_DATA_DIR` and `SV_CATALOGUE_DIR` in `/usr/share/space-visualiser/{Textures,Catalogues}` |

- **Finding the data:** `main.cpp`'s `UseBundledData` now also looks in
  `<executable>/../share/space-visualiser` (as well as the macOS bundle's `Resources`). The
  installed data is found from any prefix, and `--data`/`--catalogues` still override it. A
  build-tree `SV` has no such folder and keeps using the compiled-in folders.
- **Separate data package:** the data is in its own architecture-independent package, so a new
  build of the program doesn't re-ship 98 MB of data. `-DSV_PACKAGE_DATA=OFF` leaves it out.
- **Dependencies:** `space-visualiser` depends on `libdahlia (>= 0.1.0), libdahlia (<< 0.2~)`
  (Dahlia's SONAME includes the minor version) and on the matching `space-visualiser-data`.
  `dpkg-shlibdeps` adds the rest.
  - When packaging, `dpkg-shlibdeps` finds `libDahlia.so.0.1` in Dahlia's install
    (`CPACK_DEBIAN_PACKAGE_SHLIBDEPS_PRIVATE_DIRS`). That's why the `libdahlia` dependency is
    written out by hand.
- **Clean binary:** the installed `SV` is stripped and has no `RUNPATH` (the build tree's
  `RUNPATH` to `../Dahlia/install/lib` is dropped on install), so it uses the packaged
  `/usr/lib/libDahlia.so.0.1`.
- **Maintainer field:** `SV_PACKAGE_MAINTAINER` (default `Kingfishera`).

Checked:
- The packages and Dahlia's `libdahlia` were unpacked into a scratch root, and the packaged `SV`
  was run from there on OpenGL (SVGA3D) and Vulkan (lavapipe).
- It loaded the packaged `libDahlia.so.0.1`, and `strace` showed every texture and catalogue
  opened from the packaged `share/space-visualiser` and none from the development data folder.
- Both runs rendered Earth as in the earlier tests.
- Installing with `apt` was not tried here (no root access).

## x64 builds

Following Dahlia's x64 builds (Dahlia's `UbuntuPort.md`), Space Visualiser builds for Linux x64
with AVX2 as well as ARM64:

- **`cmake/toolchains/linux-x64-clang.cmake`**: a copy of Dahlia's. clang targets
  `x86_64-linux-gnu` with `-march=x86-64-v3`, the same baseline as Windows' `/arch:AVX2`, and links
  with lld. The amd64 multiarch libraries are found without a sysroot. It uses LLVM's strip, because
  the system strip can't read x64 binaries.
- **`cmake.sh --arch arm64|x64`**: the same logic as Dahlia's wrapper. Without `--arch`, the
  architecture comes from an existing build folder (its `CMakeSystem.cmake`), otherwise from this
  machine. For an x64 configure it adds the toolchain file. `DAHLIA_INSTALL_DIR` defaults to
  `../Dahlia/install-x64` for x64 and to `../Dahlia/install` otherwise. No install prefix is
  added; packages come from CPack.
- **`cmake/SVPackaging.cmake`**: `CPACK_DEBIAN_PACKAGE_ARCHITECTURE` follows the target
  (`amd64`/`arm64`) rather than the building machine. The data package stays `all`.
- No source changes. Space Visualiser needs no amd64 packages beyond Dahlia's.

Tested on the ARM64 VM, against Dahlia's `install-x64`:

- **Builds:** Debug and Release built with no warnings. The binaries are x86-64, and `SV` links
  `libDahliad.so.0.1` (Debug) from `../Dahlia/install-x64/lib`.
- **Tests:** `ctest` passes under qemu (Debug, 140 s).
- **Packages:** `--target package` makes `space-visualiser_1.0.0-1_amd64.deb`
  (`Architecture: amd64`). dpkg-shlibdeps resolved the amd64 dependencies: libdahlia, Boost 1.90,
  libc6, libgcc-s1 and libstdc++6. It also makes `space-visualiser-data_1.0.0-1_all.deb`, and the
  packaged `SV` is an x86-64 binary.
- **ARM64:** `./build` reconfigured with `../Dahlia/install` and no toolchain, and built.
- **Not verified:** the app's window under qemu. With lavapipe emulated, loading takes minutes and
  the window stops responding to the compositor. Each attempt ended in a SIGKILL from outside the
  process (not a crash, nor running out of memory), most likely GNOME's "not responding" prompt.
  Dahlia's `DahliaInfo` renders correctly as x64 under qemu (Dahlia's `UbuntuPort.md`), and the
  app has not been run on an x64 machine.

## Known issues / follow-ups

- **Window icon**: the package installs `space-visualiser.desktop` and the icon, so the launcher
  entry has the icon. The running window still shows a generic one: GLFW's `glfwSetWindowIcon`
  doesn't work on Wayland, where the icon comes from the `.desktop` file that matches the window's
  app ID. That needs Dahlia to set `GLFW_WAYLAND_APP_ID`/`GLFW_X11_CLASS_NAME` (to
  `space-visualiser`); Space Visualiser can't call GLFW, which is private to Dahlia.
- **Screenshots folder**: `~/Pictures` is hard-coded. On Linux, `XDG_PICTURES_DIR` (from
  `xdg-user-dir PICTURES`) is the localised name.
- **Automated runs**: a hook to quit after `SV_SCREENSHOT` (e.g. `SV_QUIT=1`) would make shutdown
  checks like the ones above possible without gdb.
- **CI**: `.github/workflows/build.yml` only builds on macOS. An `ubuntu-24.04-arm` or
  `ubuntu-24.04` job (natively x64, with `./cmake.sh --arch x64`) would be the same steps with the
  apt packages above.
- **macOS**: the `cmake.sh` and Clang-only changes have not been run on a Mac.
- Nothing has been committed.
