# macOS disk image, made by dmgbuild. Included from the top level CMakeLists.txt on macOS.
#
#   ./cmake.sh -S . -B build-release -G Ninja -DCMAKE_BUILD_TYPE=Release
#   ./cmake.sh --build build-release --target package
#
# makes SpaceVisualiser-<version>-<arch>.dmg in the build folder. The package target builds
# Space Visualiser.app (SVApp), copies it into <build>/Dmg with the textures and catalogues in its
# Resources folder (always, whatever SV_BUNDLE_DATA is), and runs cmake/SVMakeDmg.cmake. The image
# opens on a window showing the app and a link to /Applications to drag it onto, on the background
# in src/SV/Platform/macOS/DMG (Scripts/MakeDmgBackground.sh), and has the app's icon.
#
# dmgbuild (https://github.com/dmgbuild/dmgbuild) writes the window's layout without Finder, so the
# target also works without a logged-in session. A dmgbuild on PATH is used, or set SV_DMGBUILD;
# otherwise the package target installs it, the first time, into a Python virtual environment in
# <build>/dmgbuild-venv, which needs Python 3.11 or later (brew install python) and the network.
#
# The app is signed ad hoc, not with a Developer ID, and is not notarized: macOS asks the first
# time it is opened, and it must be allowed in System Settings > Privacy & Security.

set(SV_DMG_DIR ${PROJECT_SOURCE_DIR}/src/SV/Platform/macOS/DMG)
set(SV_DMGBUILD_VERSION 2.0.0)

if(CMAKE_OSX_ARCHITECTURES)
  string(REPLACE ";" "-" SV_DMG_ARCH "${CMAKE_OSX_ARCHITECTURES}")
else()
  set(SV_DMG_ARCH ${CMAKE_SYSTEM_PROCESSOR})
endif()
set(SV_DMG ${PROJECT_BINARY_DIR}/SpaceVisualiser-${PROJECT_VERSION}-${SV_DMG_ARCH}.dmg)

find_program(SV_DMGBUILD dmgbuild DOC "dmgbuild, for the package target (installed into the build folder if not found)")
set(SV_DMGBUILD_DEPENDS "")
if(SV_DMGBUILD)
  set(SV_DMGBUILD_COMMAND ${SV_DMGBUILD})
else()
  find_package(Python3 3.11 COMPONENTS Interpreter)
  set(SV_DMGBUILD_VENV ${PROJECT_BINARY_DIR}/dmgbuild-venv)
  set(SV_DMGBUILD_COMMAND ${SV_DMGBUILD_VENV}/bin/dmgbuild)
  if(Python3_Interpreter_FOUND)
    add_custom_command(OUTPUT ${SV_DMGBUILD_COMMAND}
      COMMAND ${CMAKE_COMMAND} -E rm -rf ${SV_DMGBUILD_VENV}
      COMMAND ${Python3_EXECUTABLE} -m venv ${SV_DMGBUILD_VENV}
      COMMAND ${SV_DMGBUILD_VENV}/bin/python -m pip install --quiet --disable-pip-version-check
              dmgbuild==${SV_DMGBUILD_VERSION}
      COMMENT "Installing dmgbuild ${SV_DMGBUILD_VERSION} into ${SV_DMGBUILD_VENV}"
      VERBATIM)
    set(SV_DMGBUILD_DEPENDS ${SV_DMGBUILD_COMMAND})
  endif()
endif()

# What stops the package target, if anything. SVMakeDmg.cmake checks the data again.
include(SVDataCheck)
sv_data_problem(SV_DMG_TEXTURES_PROBLEM SV_DATA_DIR "${SV_DATA_DIR}")
sv_data_problem(SV_DMG_CATALOGUES_PROBLEM SV_CATALOGUE_DIR "${SV_CATALOGUE_DIR}")
set(SV_DMG_PROBLEM "")
if(NOT CMAKE_BUILD_TYPE STREQUAL "Release")
  set(SV_DMG_PROBLEM "the disk image is made from Release builds, and this is a ${CMAKE_BUILD_TYPE} build. Configure a build folder with -DCMAKE_BUILD_TYPE=Release.")
elseif(NOT SV_DMGBUILD AND NOT Python3_Interpreter_FOUND)
  set(SV_DMG_PROBLEM "dmgbuild needs Python 3.11 or later, which was not found. Install it (brew install python) and configure again, or install dmgbuild and set SV_DMGBUILD to it.")
elseif(SV_DMG_TEXTURES_PROBLEM OR SV_DMG_CATALOGUES_PROBLEM)
  string(JOIN " " SV_DMG_PROBLEM "the disk image's app includes the textures and catalogues, but"
    ${SV_DMG_TEXTURES_PROBLEM} ${SV_DMG_CATALOGUES_PROBLEM}
    "Configure again with -DSV_DATA_DIR=... and -DSV_CATALOGUE_DIR=... (a build folder keeps the folders it was first configured with).")
endif()

if(SV_DMG_PROBLEM)
  message(STATUS "macOS disk image (package target): unavailable: ${SV_DMG_PROBLEM}")
  add_custom_target(package
    COMMAND ${CMAKE_COMMAND} -E echo "Cannot make the disk image: ${SV_DMG_PROBLEM}"
    COMMAND ${CMAKE_COMMAND} -E false
    VERBATIM)
  return()
endif()
message(STATUS "macOS disk image (package target): ${SV_DMG}")

add_custom_target(package
  COMMAND ${CMAKE_COMMAND}
          -DAPP=$<TARGET_BUNDLE_DIR:SVApp>
          -DDATA_DIR=${SV_DATA_DIR}
          -DCATALOGUE_DIR=${SV_CATALOGUE_DIR}
          -DSTAGE=${PROJECT_BINARY_DIR}/Dmg
          -DDMG=${SV_DMG}
          "-DVOLUME_NAME=Space Visualiser"
          -DDMGBUILD=${SV_DMGBUILD_COMMAND}
          -DSETTINGS=${SV_DMG_DIR}/dmg_settings.py
          -DBACKGROUND=${SV_DMG_DIR}/Background.tiff
          -DICON=${PROJECT_SOURCE_DIR}/Icons/SpaceVisualiser.icns
          -P ${PROJECT_SOURCE_DIR}/cmake/SVMakeDmg.cmake
  DEPENDS ${SV_DMGBUILD_DEPENDS}
  COMMENT "Making the Space Visualiser disk image (${SV_DMG_ARCH})"
  VERBATIM
)
add_dependencies(package SVApp)
