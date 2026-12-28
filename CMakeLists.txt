# Build script for Space Visualiser
#
#   ./cmake.sh -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug     # macOS (./cmake.ps1 on Windows)
#   ./cmake.sh --build build                  # build/SV/SV
#   ./cmake.sh --build build --target SVApp   # build/SV/Space Visualiser.app (macOS)
#   ./cmake.sh --build build --target package # Release: build/SpaceVisualiser-<version>-arm64.dmg (macOS)
#   ctest --test-dir build                    # build/SVTests/SVTests
#   ./cmake.sh --arch x64 -S . -B build-x64 -G Ninja   # Linux x64 (AVX2), see cmake.sh
#
# Space Visualiser builds against an installed Dahlia graphics engine (cmake --install of Dahlia):
# SV_DAHLIA_INSTALL_DIR, from the DAHLIA_INSTALL_DIR environment variable (cmake.sh and cmake.ps1
# set it), or ../Dahlia/install.

# 3.24 for $<LINK_LIBRARY:FRAMEWORK,...>, as Dahlia
cmake_minimum_required(VERSION 3.24...4.0)

# ---- Compiler: Clang only -------------------------------------------------------------------------
# Space Visualiser is compiled with Clang on every platform: AppleClang on macOS, clang-cl on Windows (cmake.ps1
# selects it) and clang on Linux. On Linux clang is selected here, before project(), unless a compiler
# is given with -DCMAKE_<LANG>_COMPILER; CC and CXX in the environment are ignored. Any other
# compiler is an error (below).
if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux" AND NOT CMAKE_TOOLCHAIN_FILE)
  if(NOT DEFINED CMAKE_C_COMPILER)
    find_program(SV_CLANG clang REQUIRED)
    set(CMAKE_C_COMPILER ${SV_CLANG})
  endif()
  if(NOT DEFINED CMAKE_CXX_COMPILER)
    find_program(SV_CLANGXX clang++ REQUIRED)
    set(CMAKE_CXX_COMPILER ${SV_CLANGXX})
  endif()
endif()

project(SpaceVisualiser VERSION 1.0.0 LANGUAGES C CXX)
if(APPLE)
  # Trackpad support (src/SV/Platform/Trackpad.mm) and Dahlia's Metal backend are Objective-C++
  enable_language(OBJCXX)
endif()

# Clang (Clang, AppleClang or clang-cl) for every language
foreach(LANG C CXX)
  if(NOT CMAKE_${LANG}_COMPILER_ID MATCHES "Clang")
    message(FATAL_ERROR "Space Visualiser must be compiled with Clang, but the ${LANG} compiler is "
                        "${CMAKE_${LANG}_COMPILER_ID} (${CMAKE_${LANG}_COMPILER}). Use ./cmake.sh (macOS, Linux) or "
                        "./cmake.ps1 (Windows), or pass -DCMAKE_C_COMPILER=clang "
                        "-DCMAKE_CXX_COMPILER=clang++. "
                        "If this build directory was configured with another compiler, delete it first.")
  endif()
endforeach()

# ---- Build type -----------------------------------------------------------------------------------
get_property(SV_MULTI_CONFIG GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
set(SV_BUILD_TYPES Debug Release)
if(SV_MULTI_CONFIG)
  set(CMAKE_CONFIGURATION_TYPES ${SV_BUILD_TYPES} CACHE STRING "" FORCE)
else()
  if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
  endif()
  set_property(CACHE CMAKE_BUILD_TYPE PROPERTY STRINGS ${SV_BUILD_TYPES})
  if(NOT CMAKE_BUILD_TYPE IN_LIST SV_BUILD_TYPES)
    message(FATAL_ERROR "CMAKE_BUILD_TYPE must be one of: ${SV_BUILD_TYPES} (got '${CMAKE_BUILD_TYPE}')")
  endif()
endif()

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# ---- Options --------------------------------------------------------------------------------------
set(SV_DAHLIA_INSTALL_DIR "$ENV{DAHLIA_INSTALL_DIR}" CACHE PATH "Path to the installed Dahlia graphics engine")
# The data folders default to the SV_DATA_DIR and SV_CATALOGUE_DIR environment variables (cmake.sh
# sets them to ~/dev/Space-Visualiser-Data-Files, and cmake.ps1 to ..\Space-Visualiser-Data-Files, when
# it is there), otherwise to Data Files. They are cached: a build folder keeps the folders it was
# first configured with unless -D is given.
if(DEFINED ENV{SV_DATA_DIR} AND NOT "$ENV{SV_DATA_DIR}" STREQUAL "")
  file(TO_CMAKE_PATH "$ENV{SV_DATA_DIR}" SV_DATA_DIR_DEFAULT)
else()
  set(SV_DATA_DIR_DEFAULT "${PROJECT_SOURCE_DIR}/Data Files/Textures")
endif()
if(DEFINED ENV{SV_CATALOGUE_DIR} AND NOT "$ENV{SV_CATALOGUE_DIR}" STREQUAL "")
  file(TO_CMAKE_PATH "$ENV{SV_CATALOGUE_DIR}" SV_CATALOGUE_DIR_DEFAULT)
else()
  set(SV_CATALOGUE_DIR_DEFAULT "${PROJECT_SOURCE_DIR}/Data Files/Catalogues")
endif()
# Planet textures. Overridable at runtime with --data <dir>
set(SV_DATA_DIR "${SV_DATA_DIR_DEFAULT}" CACHE PATH "Directory containing the planet textures")
# Star, galaxy, nebula and pulsar catalogues (Tools/Catalogues/download_catalogues.py). Overridable
# at runtime with --catalogues <dir>
set(SV_CATALOGUE_DIR "${SV_CATALOGUE_DIR_DEFAULT}" CACHE PATH "Directory containing the astronomical catalogues")
# macOS: copy the textures and catalogues into Space Visualiser.app (Contents/Resources), so the app
# runs from anywhere without the data folders
option(SV_BUNDLE_DATA "Copy the textures and catalogues into Space Visualiser.app" OFF)
if(WIN32)
  # Software rendering on a machine without a GPU driver (e.g. a VM): Dahlia's
  # Scripts/Install-Mesa.ps1 installs Mesa, and cmake.ps1 sets DH_MESA_DIR to it
  option(SV_USE_MESA "Run Space Visualiser's OpenGL backend on Mesa llvmpipe (copies Mesa's opengl32.dll)" OFF)
  set(SV_MESA_DIR "$ENV{DH_MESA_DIR}" CACHE PATH "Mesa installation (Dahlia's Scripts/Install-Mesa.ps1)")
  if(SV_USE_MESA AND NOT EXISTS ${SV_MESA_DIR}/bin/opengl32.dll)
    message(FATAL_ERROR "SV_USE_MESA is ON but Mesa was not found in '${SV_MESA_DIR}'. "
                        "Run Dahlia's Scripts/Install-Mesa.ps1 or set SV_MESA_DIR.")
  endif()
endif()

# ---- Dahlia ---------------------------------------------------------------------------------------
if(NOT SV_DAHLIA_INSTALL_DIR)
  set(SV_DAHLIA_INSTALL_DIR "${PROJECT_SOURCE_DIR}/../Dahlia/install" CACHE PATH
      "Path to the installed Dahlia graphics engine" FORCE)
endif()
get_filename_component(SV_DAHLIA_INSTALL_DIR "${SV_DAHLIA_INSTALL_DIR}" ABSOLUTE)
find_package(Dahlia CONFIG PATHS "${SV_DAHLIA_INSTALL_DIR}" NO_DEFAULT_PATH)
if(NOT Dahlia_FOUND)
  message(FATAL_ERROR "Cannot find an installed Dahlia in \"${SV_DAHLIA_INSTALL_DIR}\". Install "
                      "Dahlia (cmake --install of its build, or ./cmake.ps1 --install on Windows), "
                      "and set DAHLIA_INSTALL_DIR or -DSV_DAHLIA_INSTALL_DIR=... to where it is.")
endif()
message(STATUS "Using Dahlia ${Dahlia_VERSION} from \"${Dahlia_DIR}\"")

# ---- Space Visualiser -----------------------------------------------------------------------------
list(APPEND CMAKE_MODULE_PATH ${PROJECT_SOURCE_DIR}/cmake)
include(SVEmbedFile)

add_subdirectory(src/SV SV)

# ---- Packaging ------------------------------------------------------------------------------------
# Install rules, and cmake --build <build> --target package: Debian packages on Linux (CPack),
# installers on Windows (Inno Setup), a disk image on macOS (dmgbuild)
if((CMAKE_SYSTEM_NAME STREQUAL "Linux" OR WIN32) AND PROJECT_IS_TOP_LEVEL)
  include(SVPackaging)
elseif(APPLE AND PROJECT_IS_TOP_LEVEL)
  include(SVDmg)
endif()

# ---- Tests ----------------------------------------------------------------------------------------
#   cmake --build build --target SVTests && ctest --test-dir build
option(SV_BUILD_TESTS "Build Space Visualiser's tests" ${PROJECT_IS_TOP_LEVEL})
if(SV_BUILD_TESTS)
  enable_testing()
  add_subdirectory(src/SVTests SVTests)
endif()
