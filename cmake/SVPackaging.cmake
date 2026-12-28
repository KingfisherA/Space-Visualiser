# Install rules, and the packages made from them: Debian packages on Linux (CPack, below) and
# installers on Windows (Inno Setup, cmake/SVInstaller.cmake). Included from the top level
# CMakeLists.txt on Linux and Windows.
#
# Linux:
#
#   ./cmake.sh -B build-release -DCMAKE_BUILD_TYPE=Release
#   cmake --build build-release --target package     # or: cd build-release && cpack
#
# makes, in build-release:
#
#   space-visualiser_<version>_<arch>.deb      /usr/bin/SV, a desktop entry, the icon and the
#                                              AppStream metadata
#   space-visualiser-data_<version>_all.deb    the textures and catalogues (SV_DATA_DIR and
#                                              SV_CATALOGUE_DIR), in /usr/share/space-visualiser
#
# SV finds the installed data from its own location (<prefix>/bin/../share/space-visualiser, see
# main.cpp), so it works from any prefix. space-visualiser depends on Dahlia's libdahlia package
# (Dahlia's cmake/DahliaPackaging.cmake); the other library dependencies are worked out from the
# binary by dpkg-shlibdeps. Package from a Release build, against a Release install of Dahlia.
#
# Windows: the same layout (bin\SV.exe with Dahlia.dll, share\space-visualiser\Textures and
# Catalogues) in the install folder; cmake/SVInstaller.cmake makes the installers from it.

include(GNUInstallDirs)

# On Windows the data is optional (the installer then has no data component), and defaults to
# whether both folders are there. The Debian packages include it unless it is turned off.
if(WIN32 AND NOT (IS_DIRECTORY "${SV_DATA_DIR}" AND IS_DIRECTORY "${SV_CATALOGUE_DIR}"))
  set(SV_PACKAGE_DATA_DEFAULT OFF)
else()
  set(SV_PACKAGE_DATA_DEFAULT ON)
endif()
option(SV_PACKAGE_DATA
  "Install the textures and catalogues (the space-visualiser-data package, the installer's data component)"
  ${SV_PACKAGE_DATA_DEFAULT})
if(WIN32 AND NOT SV_PACKAGE_DATA)
  message(WARNING "The installer will have no textures or catalogues: SV_PACKAGE_DATA is OFF "
                  "(SV_DATA_DIR \"${SV_DATA_DIR}\", SV_CATALOGUE_DIR \"${SV_CATALOGUE_DIR}\"). Set "
                  "the SV_DATA_DIR and SV_CATALOGUE_DIR environment variables before configuring a "
                  "new build folder, or give -DSV_DATA_DIR=... -DSV_CATALOGUE_DIR=... -DSV_PACKAGE_DATA=ON.")
endif()

if(NOT CMAKE_BUILD_TYPE STREQUAL "Release")
  message(STATUS "Packages: this is a ${CMAKE_BUILD_TYPE} build; package from a Release build")
endif()

# ---- Install rules --------------------------------------------------------------------------------
install(TARGETS SV RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT Application)
if(WIN32)
  # Windows has no rpath: Dahlia.dll goes next to SV.exe. Only SV's own runtime DLLs are
  # installed, never Mesa's (SV_USE_MESA copies those into the build folder only), so the
  # installed program renders with the machine's own GPU driver.
  install(FILES $<TARGET_RUNTIME_DLLS:SV> DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT Application)
else()
install(FILES ${PROJECT_SOURCE_DIR}/src/SV/Platform/Linux/space-visualiser.desktop
  DESTINATION ${CMAKE_INSTALL_DATADIR}/applications COMPONENT Application)
# AppStream metadata (software centres, and the Flatpak and AppImage packages in packaging/)
install(FILES ${PROJECT_SOURCE_DIR}/packaging/io.github.kingfishera.SpaceVisualiser.metainfo.xml
  DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo COMPONENT Application)
install(FILES "${PROJECT_SOURCE_DIR}/Icons/SpaceVisualiser Icon.png"
  DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/512x512/apps
  RENAME space-visualiser.png COMPONENT Application)
install(FILES "${PROJECT_SOURCE_DIR}/Icons/SpaceVisualiser Icon.svg"
  DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps
  RENAME space-visualiser.svg COMPONENT Application)
endif()

if(SV_PACKAGE_DATA)
  foreach(dir IN ITEMS SV_DATA_DIR SV_CATALOGUE_DIR)
    if(NOT IS_DIRECTORY "${${dir}}")
      message(FATAL_ERROR "SV_PACKAGE_DATA: ${dir} (\"${${dir}}\") is not a folder. Set it, or "
                          "configure with -DSV_PACKAGE_DATA=OFF to leave the data out.")
    endif()
    if(NOT WIN32)
      # Now, and when installing or packaging (cpack runs the install rules): install(DIRECTORY)
      # alone would make a data package with nothing in it from an empty folder
      include(SVDataCheck)
      sv_data_problem(problem ${dir} "${${dir}}")
      if(problem)
        message(FATAL_ERROR "SV_PACKAGE_DATA: ${problem} Set it, or configure with "
                            "-DSV_PACKAGE_DATA=OFF to leave the data out.")
      endif()
      install(CODE "
        include([[${PROJECT_SOURCE_DIR}/cmake/SVDataCheck.cmake]])
        sv_data_problem(problem ${dir} [[${${dir}}]])
        if(problem)
          message(FATAL_ERROR \"Cannot package the textures and catalogues: \${problem}\")
        endif()" COMPONENT Data)
    endif()
  endforeach()
  # Leave out the folder metadata macOS and Windows Explorer leave behind
  set(SV_DATA_EXCLUDE
    PATTERN ".DS_Store" EXCLUDE PATTERN "._*" EXCLUDE
    PATTERN "Thumbs.db" EXCLUDE PATTERN "desktop.ini" EXCLUDE)
  # Without the images there are compressed (DDS) versions of
  install(CODE "
    include([[${PROJECT_SOURCE_DIR}/cmake/SVCopyTextures.cmake]])
    sv_copy_textures([[${SV_DATA_DIR}]]
                     \"\${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_DATADIR}/space-visualiser/Textures\")" COMPONENT Data)
  install(DIRECTORY "${SV_CATALOGUE_DIR}/"
    DESTINATION ${CMAKE_INSTALL_DATADIR}/space-visualiser/Catalogues COMPONENT Data ${SV_DATA_EXCLUDE})
endif()

# ---- Packages -------------------------------------------------------------------------------------
if(WIN32)
  include(SVInstaller)
  return()
endif()

set(SV_PACKAGE_MAINTAINER "Kingfishera" CACHE STRING
  "Maintainer field of the Debian packages, e.g. \"Name <email>\"")

set(CPACK_GENERATOR DEB)
set(CPACK_PACKAGE_NAME space-visualiser)
set(CPACK_PACKAGE_VENDOR Kingfishera)
set(CPACK_PACKAGE_VERSION ${PROJECT_VERSION})
set(CPACK_PACKAGE_CONTACT "${SV_PACKAGE_MAINTAINER}")
set(CPACK_PACKAGING_INSTALL_PREFIX /usr)
set(CPACK_STRIP_FILES ON)
set(CPACK_PACKAGE_DIRECTORY ${PROJECT_BINARY_DIR})
set(CPACK_INSTALL_DEFAULT_DIRECTORY_PERMISSIONS
  OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)

set(CPACK_DEB_COMPONENT_INSTALL ON)
set(CPACK_COMPONENTS_ALL Application)
if(SV_PACKAGE_DATA)
  list(APPEND CPACK_COMPONENTS_ALL Data)
endif()

set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
# The architecture built for, not the building machine's (dpkg --print-architecture, CPack's default):
# they differ when cross-compiling (cmake.sh --arch x64 on an ARM64 machine). The data package stays
# "all" (below).
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)$")
  set(CPACK_DEBIAN_PACKAGE_ARCHITECTURE amd64)
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64|ARM64)$")
  set(CPACK_DEBIAN_PACKAGE_ARCHITECTURE arm64)
endif()
set(CPACK_DEBIAN_PACKAGE_RELEASE 1)
set(CPACK_DEBIAN_PACKAGE_MAINTAINER "${SV_PACKAGE_MAINTAINER}")
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
# libDahlia is not part of these packages: let dpkg-shlibdeps find it in the Dahlia install. It
# belongs to no installed package there, so the libdahlia dependency is given below.
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS_PRIVATE_DIRS "${SV_DAHLIA_INSTALL_DIR}/${CMAKE_INSTALL_LIBDIR}")

# libDahlia's SONAME changes with the minor version (0.x minors may break compatibility)
string(REGEX MATCH "^([0-9]+)\\.([0-9]+)" _ "${Dahlia_VERSION}")
math(EXPR SV_DAHLIA_NEXT_MINOR "${CMAKE_MATCH_2} + 1")
set(SV_DAHLIA_DEPENDS
  "libdahlia (>= ${Dahlia_VERSION}), libdahlia (<< ${CMAKE_MATCH_1}.${SV_DAHLIA_NEXT_MINOR}~)")

set(CPACK_DEBIAN_APPLICATION_PACKAGE_NAME space-visualiser)
set(CPACK_DEBIAN_APPLICATION_PACKAGE_SECTION science)
set(CPACK_DEBIAN_APPLICATION_PACKAGE_DEPENDS "${SV_DAHLIA_DEPENDS}")
if(SV_PACKAGE_DATA)
  string(APPEND CPACK_DEBIAN_APPLICATION_PACKAGE_DEPENDS
    ", space-visualiser-data (= ${PROJECT_VERSION}-${CPACK_DEBIAN_PACKAGE_RELEASE})")
endif()
set(CPACK_DEBIAN_APPLICATION_DESCRIPTION "Interactive 3D visualiser of the Solar System and the universe\nFly around the Sun, planets, moons, comets and asteroids, the nearby stars and\nthe galaxies, rendered with OpenGL or Vulkan by the Dahlia graphics engine.")

set(CPACK_DEBIAN_DATA_PACKAGE_NAME space-visualiser-data)
set(CPACK_DEBIAN_DATA_PACKAGE_SECTION science)
set(CPACK_DEBIAN_DATA_PACKAGE_ARCHITECTURE all)
set(CPACK_DEBIAN_DATA_DESCRIPTION "Space Visualiser: textures and catalogues\nThe planet textures and the star, galaxy, nebula and pulsar catalogues used by\nSpace Visualiser.")

include(CPack)
