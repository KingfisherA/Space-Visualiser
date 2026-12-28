<p align="center">
  <img src="Icons/SpaceVisualiser%20Icon.svg" alt="Space Visualiser" width="200">
</p>

<h1 align="center">Space Visualiser</h1>

<p align="center">A real-time, to-scale model of the Solar System, rendered with the Dahlia graphics engine.</p>

---

Space Visualiser shows the Sun and the eight planets at their real sizes and distances. Each planet
starts at its current position, computed from JPL's Keplerian orbital elements, and then moves
under simulated N-body gravity. Each planet is turned as it is on the date (its pole and prime
meridian from the IAU's rotation models, with the precession of Earth's axis), so the side facing the
Sun, the seasons and the time of day anywhere on Earth are those of the date shown. You can go to
any date from 3000 BC to 3000 AD: the planets are placed most precisely from 1800 to 2050, and the
moons' places along their orbits are extrapolated far from the present. The stars move too (their
proper motions from the HYG database), and the constellations' lines with them. It renders:

- Planetary atmospheres with precomputed atmospheric scattering
  ([Bruneton](https://github.com/ebruneton/precomputed_atmospheric_scattering)), tuned for each planet
- Ring systems with shadows and forward scattering: Saturn's main rings from Cassini imagery, plus
  the faint dusty rings of Jupiter, Uranus and Neptune
- The Sun's photosphere in visible light (limb darkening and reddening from its temperature,
  granulation, sunspots and faculae), or its chromosphere in extreme ultraviolet, and its corona,
  with a lens flare when it is far away
- Jupiter with moving clouds, if you turn them on (Settings > Planets > Moving clouds): a simulation on
  the graphics card carries its clouds along its jets, eddies and vortices, sped up thousands of
  times. The Great Red Spot turns, storms drift, merge and fade, and Juno's cyclones ring the blue poles
- Earth's clouds and their shadows, the Sun's glint on its seas, and its city lights
- Everything in one HDR scene, bloomed and tone mapped together (Settings > Planets > Glow)
- Surface relief on the Moon, Mercury and Mars, from their elevation models, at the low sun angles
  near the terminator
- Nine spacecraft on their real paths (Voyager 1 and 2, Pioneer 10 and 11, New Horizons, Cassini,
  Juno, Parker Solar Probe and JWST, from JPL Horizons), each with its trail
- About 150 Earth satellites (the ISS, Tiangong, Hubble and the brightest others) on their orbits,
  from CelesTrak's latest orbital elements propagated with SGP4; each is shown within 30 days of
  when its orbit was measured

The scene fills the window, with a heads-up display over it:

- a top bar with the menu, a search for anything by name (planets, moons, comets, stars, nebulae,
  galaxies, clusters, pulsars, black holes and satellites), and a trail showing where the camera is;
- a toolbar of layers (labels, orbits, the ecliptic grid, asteroids, comet tails, spacecraft,
  Earth satellites, constellations, sky grids and the universe's layers);
- a time bar to pause, reverse, speed up or slow down time, or go to a date;
- an info card for the selected body or landmark, with its physical data and a button to go there
  (for a spacecraft, its launch and its place now);
- a Browse window: the solar system's bodies, places in the universe, your bookmarks, events,
  tonight's sky and tours;
- a settings drawer, and the controls (F1).

The Browse window's Tonight tab is for going out to look: from a city or any latitude and longitude,
it gives the night of the simulation's date (sunset, full darkness and sunrise), then the Moon, the
planets and the brightest stars, each with its magnitude and when it rises, is best seen in the dark
and sets, and the space stations' and Hubble's passes that can be seen. The times are in the
computer's time zone, and agree with PyEphem to within seconds for the Sun and Moon and 20 seconds
for the planets.

The Events tab finds the solar and lunar eclipses, transits of Mercury and Venus, oppositions,
conjunctions and comets' perihelia within three years of the date shown; clicking one goes to that
moment, with the camera placed to see it. The Tours tab plays guided tours (the planets, powers of
ten, and eclipses and alignments), each a series of views with captions.

The scene is drawn at the display's full resolution (two pixels to the point on a Retina display),
but for the ray-marched scenes (galaxies, nebulae, black holes, pulsars, star systems), which are
drawn at Settings > Display > Volumetric quality (High: one pixel to the point). With Adaptive
quality on (the default), their resolution is lowered while frames take longer than the display's
refresh, and raised again when there is time to spare. Settings > Display also has V-sync, a frame
rate cap and a battery saver (30 frames a second, volumetric quality Low), and by default the frame
rate drops to 30 while time is paused and nothing has moved for a few seconds.

The ray-marched scenes are added up over frames, their rays moved a little in each, into an image at
the display's full resolution, so they sharpen within a second of the camera coming to rest. Nebulae
show finer detail close up at the Ultra and Maximum qualities, where they are much slower.

The test scenes (a galaxy, black hole, pulsar, nebula or star system alone) and the camera and
renderer details are in the Developer window (Menu > Developer, or `` ` ``). A splash screen shows
loading progress while the atmospheres are precomputed and the textures load.

Developer > Performance times each part of a frame on the GPU (on Metal, Vulkan and OpenGL) and on
the CPU, with the frame time and its 1% low, and copies the figures as CSV. On Apple GPUs, passes
overlap, so each pass is given the time from when the one before it finished.

The atmospheres are precomputed the first time Space Visualiser runs, and kept in the system's cache
folder (`~/Library/Caches/Space Visualiser` on macOS, `%LOCALAPPDATA%\Space Visualiser\Cache` on
Windows, `~/.cache/space-visualiser` on Linux, about 85 MB), so later starts load them instead.
They are precomputed again whenever an atmosphere or the shaders that precompute it change. Run with
`--no-cache` to precompute them every time, or empty the cache from Developer > Renderer.

The graphics card's compiled shaders are kept there too (a few MB), and used again by the same device
and driver. OpenGL drivers needn't support this, and macOS's doesn't.

Rendering is done by [Dahlia](https://github.com/KingfisherA/GraphicsEngine), which provides Metal,
Vulkan and OpenGL 4.1 backends. Metal is the default on macOS, and OpenGL 4.1 elsewhere.

## Requirements

- CMake 3.24 or newer, and Ninja
- Clang with C++20, as Dahlia: AppleClang on macOS, clang-cl on Windows, clang on Linux. Other
  compilers (GCC, MSVC's `cl`) are rejected when configuring
- The Dahlia graphics engine, built and installed (`cmake --install`), by default in
  `../Dahlia/install` (Dahlia checked out next to this repository, with its submodules)
- Dahlia's dependencies: `glslc` (Vulkan SDK or shaderc), Boost (filesystem), GLFW 3, GLM, GLEW
  and FreeType. Optional: the Vulkan SDK and metal-cpp. See Dahlia's README for details.

On Windows, see [Windows](#windows) below. On Linux, see [Linux](#linux).

On macOS with Homebrew:

```sh
brew install cmake ninja shaderc boost glfw glm glew freetype vulkan-headers vulkan-loader
```

Dahlia's Metal backend looks for metal-cpp in `/opt/metal-cpp_macOS26_iOS26-beta` (from
[Apple](https://developer.apple.com/metal/cpp/)); configure with `-DDH_METAL_CPP_DIR=...` if it is
elsewhere.

## Getting the source

```sh
git clone https://github.com/KingfisherA/Space-Visualiser.git
git clone --recursive https://github.com/KingfisherA/GraphicsEngine.git Dahlia
```

Build and install Dahlia first (see its README). It installs to `Dahlia/install` by default:

```sh
cd Dahlia
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug   # or Release
cmake --build build
cmake --install build
```

Space Visualiser finds it through the `DAHLIA_INSTALL_DIR` environment variable, or
`-DSV_DAHLIA_INSTALL_DIR=...` when configuring, and otherwise in `../Dahlia/install`. Reinstall
Dahlia after changing it; Space Visualiser's next build picks it up.

### Textures and catalogues

The textures and catalogues are not in the repository. This downloads and builds them, in
`~/dev/Space-Visualiser-Data-Files`, where `./cmake.sh` looks for them (on Windows, give the folder
`cmake.ps1` looks in: `..\Space-Visualiser-Data-Files`):

```sh
python3 -m pip install numpy pillow scipy
python3 Tools/setup_data_files.py            # --list says what it would do; --help, its options
```

It fetches several gigabytes, and needs git and a C++ compiler to build the texture encoder. It only
makes what is missing, so run it again if a download fails, or to refresh the satellites' orbits.

The next two sections describe the files, and the scripts it runs.

### Planet textures

`./cmake.sh` (macOS and Linux) uses
`~/dev/Space-Visualiser-Data-Files/Textures` when it exists, by setting the `SV_DATA_DIR` environment
variable; otherwise Space Visualiser loads them from `Data Files/Textures`. A build folder keeps the
folder it was first configured with. You can choose another folder with `-DSV_DATA_DIR=...` when configuring, or with
`--data <dir>` when running. It expects the following files:

```
Solar System/Mercury/Mercury 1536x768.jpg
Solar System/Venus/Venus Clouds 1536x768.jpg
Solar System/Earth/NASA/1536x768/Earth.jpg
Solar System/Earth/NASA/1536x768/Earth Specular Map.jpg
Solar System/Earth/NASA/1536x768/Earth Clouds.jpg
Solar System/Earth/NASA/1536x768/Earth Night.jpg
Solar System/Mars/Mars 1536x768.jpg
Solar System/Jupiter/Jupiter Cassini Juno 1536x768.jpg
Solar System/Saturn/Saturn Cassini ISS 1536x768.png
Solar System/Saturn/Saturn Rings 8192x4.png
Solar System/Uranus/Uranus 1536x768.jpg
Solar System/Neptune/Neptune 1024x512.jpg
Solar System/Earth/Moons/Moon 1536x768.jpg
Solar System/Mars/Moons/{Phobos,Deimos} 1024x512.jpg
Solar System/Jupiter/Moons/Io 1440x720.jpg
Solar System/Jupiter/Moons/{Europa,Ganymede,Callisto} 1536x768.jpg
Solar System/Saturn/Moons/{Mimas,Enceladus,Tethys,Dione,Rhea,Iapetus} 1024x512.jpg
Solar System/Saturn/Moons/Titan 1536x768.jpg
Solar System/Uranus/Moons/{Miranda,Ariel,Umbriel,Titania,Oberon} 1024x512.jpg
Solar System/Neptune/Moons/Triton 1536x768.jpg
```

If a texture is missing, that surface is drawn black. The best version of a map beside it is loaded
instead: `Mars 8192x4096.dds` beside `Mars 1536x768.jpg`, or `Earth/NASA/8192x4096/Earth.dds` beside
`Earth/NASA/1536x768/Earth.jpg`. The largest within 32 MB is chosen: up to 8192x4096 for DDS files,
which are BC7 compressed, and 4096x2048 for JPEGs and PNGs, which take four times the memory. DDS
files are preferred at the same size, and replace the files above (the others can be missing). These
are the larger maps, and the relief maps, all optional:

```
Solar System/{Mercury,Mars}/{Mercury,Mars} 8192x4096.dds
Solar System/{Mercury,Mars}/{Mercury,Mars} Normal 4096x2048.dds
Solar System/Earth/NASA/8192x4096/{Earth,Earth Night,Earth Specular Map,Earth Clouds}.dds
Solar System/Earth/NASA/Earth Normal 4096x2048.dds
Solar System/Earth/Moons/Moon 8192x4096.dds
Solar System/Earth/Moons/Moon Normal 4096x2048.dds
Solar System/Jupiter/Jupiter Cassini Juno 8192x4096.dds
Solar System/Jupiter/Moons/{Europa,Ganymede,Callisto} 8192x4096.dds
```

DDS files hold their own mip maps, and go to the graphics card as they are. Where it has no BC7
textures (an extension in OpenGL 4.1, which macOS's OpenGL lacks), their 4096x2048 level is decoded
on the CPU instead. Packages leave out the JPEGs and PNGs that a DDS file replaces.

`Tools/Textures/` has the Python scripts used to prepare the textures (they need numpy and Pillow,
`make_earth_maps.py` SciPy, and all but `downscale_texture.py` and `make_saturn_map.py` the encoder
`bc7enc`: `encode_bc7.py` says how to build it):

- `make_base_maps.py` makes the maps of Venus, Uranus and Neptune, Saturn's rings and Earth's water from
  [Solar System Scope](https://www.solarsystemscope.com/textures/)'s (CC BY 4.0), and the small day and
  night maps of Earth from NASA's. `make_earth_maps.py` starts from its maps of Earth.
- `make_moon_maps.py` downloads and builds the moon maps from NASA's 3D Resources and the USGS
  Astrogeology global mosaics made for NASA's Planetary Data System (about 1.5 GB of downloads).
  `--size 8192x4096` writes the larger maps of the moons named after it.
- `make_planet_maps.py` builds the 8192x4096 maps of Mercury (MESSENGER) and Mars (Viking) from the
  USGS mosaics, and `make_normal_maps.py` the relief maps of the Moon (LRO LOLA), Mercury
  (MESSENGER) and Mars (MGS MOLA) from their elevation models. Both read only the rows they need
  from the multi-gigabyte mosaics (`remote_tiff.py`), about 2.6 GB in all.
- `make_earth_maps.py` builds the 8192x4096 maps of Earth (NASA Earth Observatory's Blue Marble and
  Black Marble) and its relief and seas (NOAA's ETOPO1) from about 330 MB of downloads. It needs the
  1536x768 maps beside them.
- `make_jupiter_map.py` builds Jupiter's 8192x4096 map from the
  [merged Cassini and Juno map](https://www.planetary.org/space-images/merged-cassini-and-juno)
  (NASA / JPL-Caltech / SSI / SwRI / MSSS / ASI / INAF / JIRAM / Björn Jónsson, CC BY 3.0).
- `encode_bc7.py` compresses an image to a DDS file. With `--all` it compresses the best version of
  every map that has no DDS file yet.
- `make_saturn_map.py` builds the Saturn map from Cassini data, and `downscale_texture.py` resizes
  a texture.

```sh
python3 Tools/Textures/make_base_maps.py <download cache> "Data Files/Textures"
python3 Tools/Textures/make_moon_maps.py <download cache> "Data Files/Textures"
python3 Tools/Textures/make_moon_maps.py <download cache> "Data Files/Textures" --size 8192x4096 Moon Europa Ganymede Callisto
python3 Tools/Textures/make_planet_maps.py <download cache> "Data Files/Textures"
python3 Tools/Textures/make_normal_maps.py <download cache> "Data Files/Textures"
python3 Tools/Textures/make_earth_maps.py <download cache> "Data Files/Textures"
python3 Tools/Textures/make_jupiter_map.py <download cache> "Data Files/Textures"
python3 Tools/Textures/encode_bc7.py --all "Data Files/Textures"
```

The other 435 moons have only been seen as points of light, and are drawn in plain colours.

### Star, galaxy, nebula and pulsar catalogues

Zooming out of the solar system shows the universe around it, built from published catalogues:

- **Stars:** about 110,000 stars from the HYG database. They come into view as you leave the solar
  system.
- **The Milky Way:** the galaxy model, placed and turned to match the real galaxy, with
  Sagittarius A\* at its centre.
- **Pulsars, magnetars and neutron stars:** the ATNF Pulsar Catalogue.
- **X-ray binaries:** neutron stars and stellar black holes feeding on a companion star.
- **Nebulae:** planetary nebulae, H II regions and supernova remnants, each at its measured
  distance.
- **Other galaxies:** about 44,000 galaxies, from the Local Group (Andromeda, Triangulum and the
  Magellanic Clouds) out to about 300 Mpc.

Close up, the galaxy, nebula, black hole and pulsar renderers of the test scenes take over:

- Andromeda, Triangulum, the Whirlpool, the Pinwheel, the Sombrero, NGC 1300, the Rose Galaxy, the
  Fireworks, Sunflower, Spindle, Black Eye, Bode's, Needle, Sculptor, Cigar (with its H-alpha
  wind), Cartwheel, Fried Egg and Barnard's galaxies, Fornax A and the Eye of Sauron (NGC 4151,
  with its active nucleus), and the Large and Small Magellanic Clouds (once the camera is within a
  few of their radii: from the Sun they fill so much of the sky that they would otherwise always be
  shown close up);
- the Crab, Orion, Eagle, Bubble, Blue Flash, Box, Veil, North America, Carina, Rim, Rosette,
  Flaming Star and Lagoon nebulae, and every other nebula, modelled from what the catalogues say of
  it (its kind, size and shape);
- any black hole or neutron star you go to.

One black hole test scene (Developer > Black hole > System) tears a star apart: a tidal disruption, told
in about a minute, from the star's approach to its debris falling back, striking itself and settling into a
disc that flares and fades. Its moments can be scrubbed through or held.

`./cmake.sh` uses `~/dev/Space-Visualiser-Data-Files/Catalogues`
when it exists (`SV_CATALOGUE_DIR`); otherwise they are loaded from `Data Files/Catalogues` (choose another folder with `-DSV_CATALOGUE_DIR=...` or `--catalogues <dir>`).
Download them with:

```sh
python3 Tools/Catalogues/download_catalogues.py
```

This needs only Python 3 and downloads about 60 MB. It saves each file as published (VizieR
tables with only the columns used), and the app parses them when it starts. The sources are:

| File              | Catalogue                                                                                   |
|-------------------|---------------------------------------------------------------------------------------------|
| `hygdata_v41.csv` | HYG database v4.1 ([astronexus](https://github.com/astronexus/HYG-Database))                |
| `psrcat.db`       | ATNF Pulsar Catalogue (Manchester et al. 2005)                                              |
| `hmxb.tsv`        | Galactic high-mass X-ray binaries (Fortin et al. 2023)                                      |
| `lmxb.tsv`        | Galactic low-mass X-ray binaries (Avakyan et al. 2023)                                      |
| `ungc.tsv`        | Updated Nearby Galaxy Catalog (Karachentsev et al. 2013)                                    |
| `2mrs.tsv`        | 2MASS Redshift Survey (Huchra et al. 2012), at distances from the redshifts                 |
| `NGC.csv`         | OpenNGC ([mattiaverga](https://github.com/mattiaverga/OpenNGC)): common names, position angles |
| `pne.tsv`         | Planetary nebulae with Gaia distances (Chornay & Walton 2021)                               |
| `hii.tsv`         | WISE catalogue of Galactic H II regions (Anderson et al. 2014)                              |
| `snr.tsv`         | Galactic supernova remnants with distances (Ranasinghe & Leahy 2023)                        |
| `clusters.tsv`    | Open clusters with Gaia distances (Hunt & Reffert 2023): distances for nebulae they light   |
| `satellites.tle`  | Earth satellites' orbital elements ([CelesTrak](https://celestrak.org) "stations" and "visual") |

Satellites' orbits drift from their elements within weeks, so refresh them on their own with
`python3 Tools/Catalogues/download_catalogues.py --satellites`. Satellites in deep-space orbits
(periods over 225 minutes, such as GPS) are left out: SV's SGP4 handles near-Earth orbits only.

Without the catalogues, the solar system is drawn on a black sky as before.

### Moon orbits

`src/SV/Universe/MoonData.cpp` holds the orbits and sizes of all 455 known moons of the planets.
It is generated by `Tools/Moons/make_moon_data.py` (needs numpy and scipy) from JPL's satellite
mean elements, fitted to JPL Horizons positions from 2017 to 2035. Earth's Moon uses a lunar
theory (Meeus' abridged ELP-2000/82) instead.

### Spacecraft paths

`src/SV/Universe/SpacecraftData.cpp` holds the spacecraft's paths: positions and velocities from JPL
Horizons, daily, and down to a minute apart around flybys, so that the path between them (a cubic
through each pair) stays within a few hundred km of Horizons'. It is generated by
`Tools/Spacecraft/make_spacecraft_data.py`, which also shifts each path near a planet by the error
of the app's planet there, so a flyby passes the planet as it really did.

## Building

The build is always configured in `./build`:

```sh
./cmake.sh -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug   # or Release
./cmake.sh --build build
```

In VS Code, the CMake Tools extension uses `./build` automatically (see `.vscode/settings.json`).
`cmake.sh` is a wrapper around `cmake` for macOS and Linux. It sets `DAHLIA_INSTALL_DIR` (if it is
not set), turns on ccache when it is installed, and tells macOS from Linux: on Linux it selects
`clang` and `clang++`, and on macOS it adds Homebrew's paths.

Dahlia's build options, e.g. `-DDH_NATIVE_CPU=ON` to tune a Release build for this Mac's CPU, go on
Dahlia's own configure (see Dahlia's README). Space Visualiser is GPU-bound, so measured gains from
compiler options are within noise.

### Linux

Ubuntu (tested on 26.04, ARM64) is built as Dahlia is (see Dahlia's `UbuntuPort.md`). Space
Visualiser needs nothing beyond Dahlia's packages:

```sh
sudo apt install cmake ninja-build clang lld glslc libboost-filesystem-dev libglfw3-dev libglm-dev \
  libglew-dev libfreetype-dev libvulkan-dev mesa-vulkan-drivers
```

Install Dahlia with its `./cmake.sh --install build`, then build with `./cmake.sh` as above (Debug
and Release can share Dahlia's install). The executables find `libDahlia.so` through their RPATH,
so nothing is copied. Plain `cmake` also gets clang on Linux: `CMakeLists.txt` selects it unless a
compiler is given with `-DCMAKE_<LANG>_COMPILER`, and stops if the compiler isn't Clang. A build
directory configured with another compiler has to be deleted first.

Mesa's software renderers need no build option. Vulkan uses lavapipe when there is no GPU Vulkan
driver (as in a VM), and `LIBGL_ALWAYS_SOFTWARE=1 ./build/SV/SV --opengl` puts OpenGL on llvmpipe.
On a CPU renderer, the atmospheres are precomputed with single scattering only, as on Windows.

Debian packages: from a Release build, `cmake --build build-release --target package` (CPack,
`cmake/SVPackaging.cmake`) makes `space-visualiser` (`/usr/bin/SV`, a desktop entry and the icon)
and `space-visualiser-data` (the textures and catalogues, in `/usr/share/space-visualiser`, where
the installed `SV` finds them). They need Dahlia's `libdahlia` package. Packaging
fails if either data folder is missing or empty; `-DSV_PACKAGE_DATA=OFF` leaves the data out on
purpose.

x64 (AVX2): `./cmake.sh --arch x64` builds for x64 CPUs with AVX2 (`-march=x86-64-v3`, the same
baseline as Windows' `/arch:AVX2`), as Dahlia's `./cmake.sh --arch x64` does, against
`../Dahlia/install-x64` (install Dahlia for x64 first). It uses
`cmake/toolchains/linux-x64-clang.cmake`. On an ARM64 machine clang cross-compiles against the amd64
multiarch libraries Dahlia's README lists (Space Visualiser needs no others), and the x64 programs
run under qemu. `--build` and later configures read the architecture from the build folder:

```sh
./cmake.sh --arch x64 -S . -B build-x64 -G Ninja -DCMAKE_BUILD_TYPE=Release
./cmake.sh --build build-x64
cmake --build build-x64 --target package   # space-visualiser_<version>_amd64.deb (data: _all)
```

AppImage and Flatpak: distribution-independent packages, with Dahlia and the textures and
catalogues bundled, for `--arch arm64` or `--arch x64`. They need Dahlia's working copy and the data
next to this repository (`../Dahlia`, whose `packaging/` they use, and
`../Space-Visualiser-Data-Files/Data Files`):

```sh
Scripts/Package_AppImage.sh --arch x64   # build-appimage-x64/SpaceVisualiser-<version>-x86_64.AppImage
Scripts/Build_Flatpak.sh --arch arm64    # build-flatpak/SpaceVisualiser-<version>-aarch64.flatpak
```

- **AppImage.** It is built in an Ubuntu 24.04 container (podman or docker), so it runs on
  Ubuntu 24.04, Debian 13, Fedora 40 and later.
- **Flatpak.** It uses `packaging/flatpak/io.github.kingfishera.SpaceVisualiser.yml` on the
  freedesktop 25.08 runtime (Flathub, added as a user remote). `--install` also installs the build.
  Screenshots go to `~/Pictures/Space Visualiser`, the only folder outside its sandbox it can write.

The AppStream metadata is `packaging/io.github.kingfishera.SpaceVisualiser.metainfo.xml` (also in
the `space-visualiser` Debian package).

### Windows

Windows ARM64 is built as Dahlia is (see Dahlia's `WindowsPort.md`): Visual Studio 2026 with the
MSVC ARM64 build tools and the C++ Clang Compiler for Windows component, Ninja, vcpkg and the
LunarG Vulkan SDK. Space Visualiser and its vcpkg libraries are compiled with clang-cl (the
`arm64-windows-clangcl` triplet in `cmake/triplets`), as Dahlia is. Every CMake command goes through
`./cmake.ps1`, which enters the developer shell and sets the environment up:

- `DAHLIA_INSTALL_DIR`: the installed Dahlia, `..\Dahlia\install` unless already set (install it
  with Dahlia's `./cmake.ps1 --install ./build`; Debug and Release can share it);
- `VCPKG_ROOT`: Dahlia's vcpkg (`Libraries\vcpkg`) unless already set. `vcpkg.json` asks for glm
  and Boost.Filesystem at the same baseline as Dahlia's, so they match the ones Dahlia was built
  with;
- `VULKAN_SDK`: the version Dahlia pins (Dahlia's `Scripts\Install-VulkanSDK.ps1`);
- `DH_MESA_DIR`: Mesa's software renderers (Dahlia's `Scripts\Install-Mesa.ps1`).

`DAHLIA_SOURCE_DIR` names Dahlia's source checkout, if it is not the install's parent folder.

```powershell
./cmake.ps1 -S . -B build                                  # Debug
./cmake.ps1 -S . -B build-release "-DCMAKE_BUILD_TYPE=Release"
./cmake.ps1 --build ./build
./cmake.ps1 -E chdir build ctest --output-on-failure
./build/SV/SV.exe
```

On a machine without a GPU driver (e.g. a VM), configure with `-DSV_USE_MESA=ON` to copy Mesa's
DLLs next to `SV.exe`: OpenGL then runs on llvmpipe, and Vulkan on lavapipe (registered by
`Install-Mesa.ps1`). Dahlia's DLL (`Dahlia.dll`, or `Dahliad.dll` in Debug) is copied next to
`SV.exe` and `SVTests.exe` on every build.

Rendering on the CPU is slow. On llvmpipe or lavapipe, the atmospheres are precomputed with single
scattering only (the console says so), so loading takes about 20 seconds instead of many minutes
(and the next start, with the atmospheres cached, much less).

#### Installers

`--target package` makes an installer with [Inno Setup](https://jrsoftware.org/isinfo.php) 6.7 or
later (`winget install JRSoftware.InnoSetup`), from a Release build, for the build's architecture:

```powershell
./cmake.ps1 -S . -B build-release "-DCMAKE_BUILD_TYPE=Release"     # ARM64
./cmake.ps1 --build ./build-release --target package               # build-release/SpaceVisualiser-1.0.0-arm64-Setup.exe
./cmake.ps1 -Arch x64 -S . -B build-x64 "-DCMAKE_BUILD_TYPE=Release"
./cmake.ps1 --build ./build-x64 --target package                   # build-x64/SpaceVisualiser-1.0.0-x64-Setup.exe
```

The installer puts `bin\SV.exe` and `Dahlia.dll` in Program Files, with the textures and
catalogues in `share\space-visualiser` as an optional component (included when `SV_PACKAGE_DATA` is
on, by default when both data folders exist). It installs the Microsoft Visual C++ Redistributable
it carries (`vc_redist.<arch>.exe`, from Visual Studio) when the computer's runtime is missing or
older than the one Space Visualiser was built with. It never installs Mesa, even from a build
configured with `SV_USE_MESA`: the installed program renders with the computer's own graphics driver,
and the installer warns when there is no Vulkan driver. The x64 installer also warns on a processor
without AVX2. Its wizard follows Windows' light or dark mode, with images that
`Scripts/MakeInstallerImages.ps1` makes from the icon. See `cmake/SVInstaller.cmake` and
`src/SV/Platform/Windows/Installer/SpaceVisualiser.iss`.

When the data is somewhere other than `Data Files`, give its folders, and turn `SV_PACKAGE_DATA` on
(it is cached, so a build folder first configured without the data keeps it off until you do):

```powershell
./cmake.ps1 -S . -B build-release "-DSV_DATA_DIR=C:/dev/Space-Visualiser-Data-Files/Textures" `
  "-DSV_CATALOGUE_DIR=C:/dev/Space-Visualiser-Data-Files/Catalogues" -DSV_PACKAGE_DATA=ON
```

macOS and Explorer metadata (`.DS_Store`, `._*`, `Thumbs.db`, `desktop.ini`) in the data folders is
left out.

Outputs:

| Path                                | Contents                                |
|-------------------------------------|-----------------------------------------|
| `build/SV/SV`                       | Space Visualiser executable             |
| `build/SV/Space Visualiser.app`     | macOS app bundle (see below)            |
| `build/SV/libSVLib.a`               | Everything but `main`, linked by the above and the tests |
| `build/SVTests/SVTests`             | The tests (see below)                   |

### Tests

```sh
ctest --test-dir build            # or build/SVTests/SVTests [part of a test's name]
```

The tests cover what needs no window or graphics device: the planets' orbits and rotation against
known dates (equinoxes, solstices, JPL Horizons positions), the gravity simulation, the stars'
proper motions, the spacecraft's paths (Voyager 2 at Neptune), SGP4 against Vallado's test case, rises, sets, twilight and satellite passes against PyEphem, the event finder (eclipses and
transits on their dates), the calendar, the settings file, the search, the choice of texture
files, the compressed images, the atmosphere cache's keys and the shader cache's files. Configure
with `-DSV_BUILD_TESTS=OFF` to leave them out.

### macOS app bundle

```sh
cmake --build build --target SVApp
open "build/SV/Space Visualiser.app"
```

This builds `Space Visualiser.app` with the Space Visualiser icon and an ad-hoc signature. It
carries its libraries in `Contents/Frameworks` (`libDahlia`, and the Homebrew libraries it and
Space Visualiser load, with their own dependencies: see `cmake/BundleDylibs.cmake`), so it runs on
a Mac without Homebrew. (The Vulkan backend still needs MoltenVK installed.)

The textures and catalogues are loaded from `SV_DATA_DIR` and `SV_CATALOGUE_DIR`, as for the plain
executable. Configure with `-DSV_BUNDLE_DATA=ON` to copy them into the app's `Contents/Resources`
(about 90 MB), which the app then uses wherever it is moved to. `--data` and `--catalogues` still
override either.

#### Disk image

`--target package` makes a disk image to install Space Visualiser from, from a Release build:

```sh
./cmake.sh -S . -B build-release -G Ninja -DCMAKE_BUILD_TYPE=Release
./cmake.sh --build build-release --target package    # build-release/SpaceVisualiser-1.0.0-arm64.dmg
```

It opens on a window showing `Space Visualiser.app` and a link to `Applications` to drag it onto,
on a night sky background, with the app's icon as the disk's icon. The app always carries the
textures and catalogues (whatever `SV_BUNDLE_DATA` is), so it is about 60 MB, and the target
fails if either data folder is missing or empty. The image is made by
[dmgbuild](https://github.com/dmgbuild/dmgbuild), which needs no Finder, so it works over SSH and
in CI too. A `dmgbuild` on `PATH` is used (or set `SV_DMGBUILD`). Otherwise the first `package`
installs it into a Python virtual environment in `build-release/dmgbuild-venv`, which needs Python
3.11 or later (`brew install python`) and the network. See `cmake/SVDmg.cmake` and
`cmake/SVMakeDmg.cmake`. The window's layout is in `src/SV/Platform/macOS/DMG/dmg_settings.py`,
and its background is made by `Scripts/MakeDmgBackground.sh` (needs Inkscape).

The app is signed ad hoc, not with a Developer ID, and is not notarized. So macOS will not open it
the first time it is opened from a downloaded image: allow it in System Settings > Privacy &
Security ("Open Anyway"), or run `xattr -dr com.apple.quarantine "/Applications/Space Visualiser.app"`.

### Continuous integration

`.github/workflows/build.yml` builds Debug and Release on macOS, runs the tests, and keeps the
Release app bundle (without the data) as an artifact. It runs on GitHub Actions or on Forgejo/Gitea
Actions with a macOS runner. It checks Dahlia out beside Space Visualiser from the repository
variable `DAHLIA_REPOSITORY` (or `KingfisherA/GraphicsEngine`), with the secret `DAHLIA_TOKEN` if
that is private, downloads metal-cpp from Apple, and builds and installs Dahlia before Space
Visualiser.

### Icons

Two files in `Icons/` are generated from `Icons/SpaceVisualiser Icon.svg`:
`SpaceVisualiser.icns` (the app bundle icon) and `SpaceVisualiser Icon.png` (the splash screen
image, embedded in the executable). If you edit the SVG, run `Scripts/MakeIcons.sh` (needs
Inkscape) to regenerate them.

`SpaceVisualiser.ico`, the Windows icon, is made from `SpaceVisualiser Icon.png` by
`Scripts/MakeIco.ps1` (PowerShell and .NET only), at sizes from 16 to 256 pixels. `src/SV/Platform/SV.rc`
embeds it in `SV.exe` as the executable's icon, under the name `GLFW_ICON`, which GLFW also uses
for the window's title bar and taskbar button. Run the script again after regenerating the PNG.

### Fonts

The interface uses [Inter](https://rsms.me/inter/) (SIL Open Font License) with the
[Lucide](https://lucide.dev) icons (ISC License) merged in, embedded in the executable. The files in
`Fonts/` are subsets with only the characters and icons used: after adding an icon to
`src/SV/UI/Icons.hpp`, run `Scripts/MakeFonts.sh` (needs `pyftsubset` from fonttools) to rebuild
them.

## Running

```sh
./build/SV/SV                 # Metal on macOS, OpenGL 4.1 elsewhere
./build/SV/SV --opengl        # OpenGL 4.1
./build/SV/SV --vulkan        # Vulkan 1.3
./build/SV/SV --data <dir>    # Load the textures from <dir>
./build/SV/SV --catalogues <dir>  # Load the catalogues from <dir>
```

The settings, bookmarks and recent searches are saved to `settings.ini`, and the positions of the
Browse and Developer windows to `imgui.ini`, in a per-user settings folder:
`~/Library/Application Support/Space Visualiser` on macOS, `%APPDATA%\Space Visualiser` on Windows,
or `~/.config/space-visualiser` elsewhere. Delete them to restore the defaults (each settings tab also
has a Reset button).

### Controls

| Input                                           | Action                                   |
|-------------------------------------------------|------------------------------------------|
| Drag / two-finger scroll                        | Orbit                                    |
| Right drag, Option + drag / Shift + scroll      | Pan                                      |
| Mouse wheel, Shift + drag / pinch, Cmd + scroll | Zoom                                     |
| Click                                           | Select a body or landmark (and its menu) |
| W / A / S / D                                   | Move (slowing as you near a surface)     |
| Cmd + K (Ctrl + K)                              | Find anything                            |
| Cmd + E / Cmd + ,                               | Browse / settings                        |
| F1 or ?                                         | The controls                             |
| Esc                                             | Close the top window, then the info card |
| Space / R / `,` / `.` / N                       | Pause / reverse / slower / faster / now  |
| L / O / G / B / T / P / I / C / U               | Labels / orbits / grid / asteroids / comet tails / spacecraft / satellites / constellations / universe |
| `-` / `=`                                       | Decrease / increase exposure             |
| H                                               | Hide the interface                       |
| F12                                             | Screenshot (Pictures/Space Visualiser)   |
| `` ` ``                                         | Developer window                         |
| 1 / 2 / 3                                       | Solid / wireframe / points               |

(Cmd is Ctrl on Windows and Linux.) Going to a body flies to it and then follows it; panning or
moving stops following it.

To go somewhere:
- find it by name (Cmd + K): the solar system's bodies, and the catalogues' stars, nebulae,
  galaxies, clusters, pulsars and black holes;
- or pick it in Browse, or from Menu > Go to;
- or click a label in the viewport, or the sky near an object. Hovering over the sky rings and names
  the object a click would select, including pulsars, black holes and small nebulae too faint or
  small to see from the solar system.
- Click the places in the top bar's trail to go back up (to a moon's planet, the solar system, the
  Milky Way, ...).

Close up, a black hole or neutron star is shown by the black hole or pulsar renderer.

### Starting in a given state

Environment variables start the app in a given state, for checking a change without clicking
through the interface (`src/SV/Application/DebugHooks.hpp` has the details):

| Variable                           | Starts                                                        |
|------------------------------------|---------------------------------------------------------------|
| `SV_START=<body>`                  | At a body of the solar system                                 |
| `SV_DATE="YYYY-MM-DD HH:MM"`       | At a date (UTC)                                               |
| `SV_PAUSE=1`                       | With time paused                                              |
| `SV_NO_BC7=1`                      | Decoding compressed textures on the CPU                       |
| `SV_ZOOM=<distance>`               | At a distance: the body's radii, parsecs, or Schwarzschild radii |
| `SV_TURN=<pitch>,<yaw>`            | With the camera turned (degrees)                              |
| `SV_LANDMARK=<name>`               | At a landmark of the catalogues                               |
| `SV_GALAXY`, `SV_COMPACT`, `SV_NEBULA`, `SV_STARS=<index>` | In a test scene                       |
| `SV_EXOPLANET=<index>`                        | With `SV_LANDMARK` at a planetary system: at this planet |
| `SV_TIME=<seconds>`                           | With what is animated held at this moment          |
| `SV_SPIN=<degrees>`                           | With the camera turning, this far a second         |
| `SV_STAR_VIEW`, `SV_SKY_GRID=<index>` | With a star surface view, or the constellations and a sky grid |
| `SV_UI=<list>`                     | With windows open (settings, help, about, browse, developer, events, tonight, hidden, search=<text>) |
| `SV_JUPITER=1`                     | With Jupiter's moving clouds (0 without), whatever the settings |
| `SV_TOUR=<index>`                  | Playing a tour                                                |
| `SV_SCREENSHOT=<seconds>`          | Saving a screenshot this long after loading                   |
| `SV_PROFILE=<seconds>`             | Profiling, printing the frame's times as CSV after this long  |

For example, `SV_START=Moon SV_DATE="2026-08-12 17:30" SV_PAUSE=1 ./build/SV/SV`.

## Repository layout

```
CMakeLists.txt          Top level: build type, options, the installed Dahlia
cmake.sh, cmake.ps1     CMake wrappers for macOS/Linux and Windows
vcpkg.json              Windows dependencies (vcpkg)
.github/workflows/      Continuous integration (macOS build and tests)
cmake/                  CMake helpers (file embedding, app bundle Info.plist and libraries, packages,
                        the Linux x64 toolchain in cmake/toolchains)
src/SV/                 Space Visualiser sources and CMakeLists.txt
src/SVTests/            The tests
Shaders/                Shaders (Vulkan GLSL, compiled to SPIR-V and embedded at build time)
Icons/                  Space Visualiser icon (SVG source, generated .icns, .png and .ico)
credits.txt             The credits the About window shows (menu > About and credits), embedded in the
                        executable: add whatever new maps, data or libraries need crediting
Fonts/                  The interface's fonts (subsets of Inter and Lucide, with their licences)
Scripts/                Helper scripts (icon, font and installer image generation)
Tools/Textures/         Texture preparation scripts (maps, larger maps, relief maps, compression)
Tools/Catalogues/       Catalogue download script
Tools/Moons/            Moon orbit generator (src/SV/Universe/MoonData.cpp)
Tools/Spacecraft/       Spacecraft path generator (src/SV/Universe/SpacecraftData.cpp)
```
