# Windows ARM64 port: summary

How Space Visualiser was made to build and run on Windows ARM64 (December 2026), following
Dahlia's port (Dahlia's `WindowsPort.md`). Windows x64 is the next step, after Dahlia's.

## Toolchain and dependencies

The same as Dahlia's:

| Piece | How |
|---|---|
| Compiler | **clang-cl** (VS 2026's "C++ Clang Compiler for Windows" component) and `lld-link`, with MSVC 14.52's ARM64 headers, C++ library and `/MD` runtime, as Dahlia |
| Generator | Ninja (the copy that ships with VS) |
| Dahlia | The installed package (`cmake --install` of Dahlia, Debug and Release side by side), found through `DAHLIA_INSTALL_DIR` |
| Libraries | vcpkg in manifest mode with Dahlia's checkout (`Dahlia/Libraries/vcpkg`). `vcpkg.json` asks for glm and Boost.Filesystem, which Dahlia's package needs (`find_dependency`), at the same baseline as Dahlia's, so they match `Dahlia.dll`. Triplet `arm64-windows-clangcl` (`cmake/triplets`, a copy of Dahlia's: static libraries, the DLL C runtime, compiled with clang-cl) |
| Vulkan SDK | The version Dahlia pins (Dahlia's `Scripts/VulkanSDKVersion.txt`), for glslc |
| Software rendering | Mesa from Dahlia's `Scripts/Install-Mesa.ps1` (`C:\Mesa\ARM64`) |

## `./cmake.ps1` wrapper

Adapted from Dahlia's. Every CMake command goes through it, and it passes its arguments on to
CMake. First it:

1. Sets `DAHLIA_INSTALL_DIR` to `..\Dahlia\install` unless it is set, and checks that Dahlia is
   installed there. `DAHLIA_SOURCE_DIR` (default: the install's parent) is where Dahlia's scripts
   and vcpkg are.
2. Sets `VCPKG_ROOT` to Dahlia's vcpkg unless it is set, and bootstraps it if needed.
3. Enters the ARM64 developer shell, sets `VULKAN_SDK` and puts its `Bin` on PATH.
4. Sets the vcpkg triplets and `DH_MESA_DIR`.
5. When configuring, adds `-G Ninja`, clang-cl as the C and C++ compiler, the vcpkg toolchain,
   triplets and `VCPKG_OVERLAY_TRIPLETS=cmake/triplets`, and `-DSV_DAHLIA_INSTALL_DIR`.

It restores the caller's environment afterwards and returns CMake's exit code.

```powershell
./cmake.ps1 -S . -B build [-DSV_USE_MESA=ON]
./cmake.ps1 --build ./build
./cmake.ps1 -E chdir build ctest --output-on-failure
```

## CMake changes

- **Installed Dahlia everywhere** (macOS too): `find_package(Dahlia CONFIG)` in
  `SV_DAHLIA_INSTALL_DIR` (from `DAHLIA_INSTALL_DIR`, default `../Dahlia/install`) replaces
  `add_subdirectory(../Dahlia)` and `SV_DAHLIA_DIR`. Targets are `Dahlia::Dahlia`,
  `Dahlia::ImGui` and `Dahlia::DahliaTools`. `cmake.sh` sets `DAHLIA_INSTALL_DIR`, and CI builds
  and installs Dahlia before Space Visualiser.
- **`sv_target_defaults`** has the settings of Dahlia's `dahlia_target_defaults`, which the
  installed package doesn't provide: C++20 (and Objective-C++20 on Apple), the
  `MultiThreaded[Debug]DLL` runtime, `CONFIG_DEBUG`/`CONFIG_RELEASE`, and on Windows
  `/utf-8 /Zc:__cplusplus /permissive- /wd4251 /wd4275`, `NOMINMAX`, `WIN32_LEAN_AND_MEAN` and
  `_CRT_SECURE_NO_WARNINGS`.
  - `/Zc:preprocessor` is passed to `cl` only. clang-cl's preprocessor already conforms, and
    clang-cl warns that the option is unused.
  - Warnings depend on the command line style (`CMAKE_CXX_COMPILER_FRONTEND_VARIANT`), not on the
    compiler: `-Wall -Wextra` for GCC-style compilers and `/W4` for `cl` and clang-cl. clang-cl
    reads `-Wall` as `-Weverything`, which gave about 30,000 warnings.
- **Runtime DLLs** (`sv_copy_runtime_dlls`): an always-run target copies `Dahlia.dll`
  (`Dahliad.dll` in Debug) next to `SV.exe` and `SVTests.exe`, so a reinstalled Dahlia is picked up
  even when the executable isn't relinked.
- **`SV_USE_MESA` / `SV_MESA_DIR`** (Windows): copies Mesa's DLLs, minus its `vulkan-1.dll`, next to
  `SV.exe`; turning it off removes `opengl32.dll` again.
- **Icon**: `Scripts/MakeIco.ps1` (PowerShell and .NET's System.Drawing) makes
  `Icons/SpaceVisualiser.ico` (16 to 256 pixels, PNG-compressed) from `SpaceVisualiser Icon.png`.
  `src/SV/Platform/SV.rc` embeds it in `SV.exe` as `GLFW_ICON`: Explorer shows it as the
  executable's icon, and GLFW loads it for the window's title bar and taskbar button.

## Source changes

- `main.cpp`: the executable's folder from `GetModuleFileNameW` on Windows.
- `/W4` warnings fixed: locals and parameters that hid others (`Application.cpp`,
  `UniverseRenderer.cpp`, `Catalogue.cpp`, `Comet`, `Spacecraft`), and explicit `float` conversions
  (`AtmospherePrecomputer.cpp`, `Catalogue.cpp`).
- **Software rendering**: Dahlia's `GPUContext::IsSoftwareRenderer()` (from the device name,
  `GPUContext::GetDeviceName()`, and on Vulkan the CPU device type) says when rendering is on the
  CPU. The device is shown on startup and in the Developer panel. On llvmpipe, lavapipe, softpipe,
  SwiftShader or the Microsoft Basic Render Driver (`Planet.cpp`):
  - the atmospheres are precomputed with single scattering only (1 order instead of 4), so the sky
    is a little darker;
  - the vacuums of airless bodies (Mercury and each planet's moons, about half of the ~20
    precomputations) are not precomputed: `AtmospherePrecomputer::ClearAsVacuum` clears their
    textures to what a vacuum gives (transmittance 1, no scattering or sky irradiance).

  With 4 orders, llvmpipe had not finished after 7 minutes, all in one frame. With 2, it loaded
  in about 200 s; now it loads in about 20 s. GPUs are unchanged.
- **Vulkan shutdown**: `Application::OnDestroy` now also releases `spacecraftRenderer` and the
  followed and travelled-to bodies. They outlived Dahlia's device, so the validation layer reported
  83 leaked objects and the app crashed on exit (0xC0000005). This affects every platform, not
  only Windows.
- `SV_SCREENSHOT=<seconds>` now counts from the end of loading, as documented. It counted from
  start up, so on llvmpipe (minutes of loading) it saved the first loaded frame, before anything was
  drawn.

## Verification

- Debug and Release build with no warnings from Space Visualiser code. `SV.exe` has machine type
  `AA64` and loads `Dahliad.dll` (Debug) or `Dahlia.dll` (Release).
- `ctest` passes in Debug and Release.
- `SV.exe` has the icon resource `GLFW_ICON`, and the running window's class has it (big and small).
  `Win32 LoadImage` reads the `.ico` at 16 to 256 pixels.
- Results in the VM, with `-DSV_USE_MESA=ON` (VMware SVGA 3D has no GL or Vulkan), the data in
  `C:/dev/Space-Visualiser-Data-Files`, and
  `SV_START=Earth SV_PAUSE=1 SV_DATE="2026-08-12 17:30" SV_SCREENSHOT=<s>`:

  | Backend | Result |
  |---|---|
  | `--opengl` | llvmpipe, OpenGL 4.6 Core. Earth with its atmosphere, night lights and aurora, the grid, stars and nebulae. Screenshot saved; exits with 0. Debug and Release |
  | `--vulkan` | llvmpipe (lavapipe), Vulkan 1.4. The same image as OpenGL. Screenshot saved; exits with 0, with no validation errors |

  Lavapipe is found through the user environment variable `VK_ADD_DRIVER_FILES`, which
  `Install-Mesa.ps1` sets. Shells started before it ran don't have it, and Vulkan then reports
  "No suitable Vulkan GPU found".

## Known issues / follow-ups

- **Loading on llvmpipe** precomputes every atmosphere in one long frame. Spreading the precompute
  over frames (one atmosphere a frame) would keep the window responsive, and would let a GPU-quality
  precompute run on the CPU too.
- **macOS**: the switch to the installed Dahlia (`cmake.sh`, CI, `SVApp`'s bundled `libDahlia`) has
  not been built on macOS.
- **x64**: extend `cmake.ps1` with an architecture switch, when Dahlia's does.
- Nothing has been committed.
