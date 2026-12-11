# Windows installers, made by Inno Setup 6.7 or later. Included from cmake/SVPackaging.cmake on
# Windows, after the install rules.
#
#   ./cmake.ps1 -S . -B build-release "-DCMAKE_BUILD_TYPE=Release"            # ARM64
#   ./cmake.ps1 --build build-release --target package
#   ./cmake.ps1 -Arch x64 -S . -B build-x64 "-DCMAKE_BUILD_TYPE=Release"      # x64 (AVX2)
#   ./cmake.ps1 --build build-x64 --target package
#
# makes SpaceVisualiser-<version>-<arm64|x64>-Setup.exe in the build folder. The package target
# installs the Application (and Data) components into <build>/Installer, then compiles
# src/SV/Platform/Windows/Installer/SpaceVisualiser.iss with ISCC. The installer:
#
#   - installs bin\SV.exe and Dahlia.dll, and share\space-visualiser\Textures and Catalogues when
#     SV_PACKAGE_DATA is on (an optional component), in Program Files, for all users
#   - installs the Microsoft Visual C++ Redistributable for the architecture (vc_redist.<arch>.exe
#     from Visual Studio, found when configuring) when the runtime is missing or older than the
#     one SV was built with
#   - does not install Mesa: SV renders with the machine's own GPU driver (it warns when no Vulkan
#     driver is installed), and the x64 installer warns on a CPU without AVX2
#
# Inno Setup: winget install JRSoftware.InnoSetup, or https://jrsoftware.org/isdl.php. ISCC is
# looked for on PATH and in Inno Setup 6's usual install folders, or set SV_ISCC.

set(SV_INSTALLER_DIR ${PROJECT_SOURCE_DIR}/src/SV/Platform/Windows/Installer)
string(TOLOWER "${CMAKE_CXX_COMPILER_ARCHITECTURE_ID}" SV_INSTALLER_ARCH)

set(_sv_pf86 "ProgramFiles(x86)")
find_program(SV_ISCC ISCC
  HINTS
    "$ENV{LOCALAPPDATA}/Programs/Inno Setup 6"
    "$ENV{ProgramFiles}/Inno Setup 6"
    "$ENV{${_sv_pf86}}/Inno Setup 6"
    "[HKEY_CURRENT_USER\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Inno Setup 6_is1;InstallLocation]"
    "[HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Inno Setup 6_is1;InstallLocation]"
    "[HKEY_LOCAL_MACHINE\\SOFTWARE\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Inno Setup 6_is1;InstallLocation]"
  DOC "Inno Setup's command line compiler (ISCC.exe), for the package target")

# The VC++ Redistributable of the toolset SV is built with: VCToolsRedistDir is set by the VS
# developer environment (cmake.ps1), and VS's Redist folder is also searched from the compiler's
# path (clang-cl is in VC/Tools/Llvm/<host>/bin)
get_filename_component(_sv_vc_dir "${CMAKE_CXX_COMPILER}/../../../../.." ABSOLUTE)
file(GLOB _sv_redist_dirs LIST_DIRECTORIES true "${_sv_vc_dir}/Redist/MSVC/14.*")
list(SORT _sv_redist_dirs COMPARE NATURAL ORDER DESCENDING)
find_file(SV_VC_REDIST vc_redist.${SV_INSTALLER_ARCH}.exe
  HINTS "$ENV{VCToolsRedistDir}" ${_sv_redist_dirs}
  NO_DEFAULT_PATH
  DOC "The Microsoft Visual C++ Redistributable the installer includes")

# What stops the package target, if anything
set(SV_INSTALLER_PROBLEM "")
if(NOT CMAKE_BUILD_TYPE STREQUAL "Release")
  set(SV_INSTALLER_PROBLEM "the installer is made from Release builds, and this is a ${CMAKE_BUILD_TYPE} build. Configure a build folder with -DCMAKE_BUILD_TYPE=Release.")
elseif(NOT SV_INSTALLER_ARCH MATCHES "^(x64|arm64)$")
  set(SV_INSTALLER_PROBLEM "installers are made for x64 and ARM64, not '${CMAKE_CXX_COMPILER_ARCHITECTURE_ID}'.")
elseif(NOT SV_ISCC)
  set(SV_INSTALLER_PROBLEM "Inno Setup 6.7 or later was not found. Install it (winget install JRSoftware.InnoSetup) and configure again, or set SV_ISCC to ISCC.exe.")
elseif(NOT SV_VC_REDIST)
  set(SV_INSTALLER_PROBLEM "vc_redist.${SV_INSTALLER_ARCH}.exe was not found in Visual Studio's VC\\Redist\\MSVC folder. Set SV_VC_REDIST to it.")
endif()

if(SV_INSTALLER_PROBLEM)
  message(STATUS "Windows installer (package target): unavailable: ${SV_INSTALLER_PROBLEM}")
  add_custom_target(package
    COMMAND ${CMAKE_COMMAND} -E echo "Cannot make the installer: ${SV_INSTALLER_PROBLEM}"
    COMMAND ${CMAKE_COMMAND} -E false
    VERBATIM)
  return()
endif()
message(STATUS "Windows installer (package target): ${SV_INSTALLER_ARCH}, Inno Setup ${SV_ISCC}, "
               "${SV_VC_REDIST}")

set(SV_INSTALLER_STAGE ${PROJECT_BINARY_DIR}/Installer)
set(SV_INSTALLER_COMMANDS
  COMMAND ${CMAKE_COMMAND} -E rm -rf ${SV_INSTALLER_STAGE}
  COMMAND ${CMAKE_COMMAND} --install ${PROJECT_BINARY_DIR} --prefix ${SV_INSTALLER_STAGE}/Application
          --component Application
)
if(SV_PACKAGE_DATA)
  list(APPEND SV_INSTALLER_COMMANDS
    COMMAND ${CMAKE_COMMAND} --install ${PROJECT_BINARY_DIR} --prefix ${SV_INSTALLER_STAGE}/Data
            --component Data)
  set(SV_INSTALLER_HAS_DATA 1)
else()
  set(SV_INSTALLER_HAS_DATA 0)
endif()

add_custom_target(package
  ${SV_INSTALLER_COMMANDS}
  COMMAND ${SV_ISCC} /Q
          /DAppVersion=${PROJECT_VERSION}
          /DArch=${SV_INSTALLER_ARCH}
          /DStageDir=${SV_INSTALLER_STAGE}
          /DHasData=${SV_INSTALLER_HAS_DATA}
          /DVCRedist=${SV_VC_REDIST}
          /DOutputDir=${PROJECT_BINARY_DIR}
          ${SV_INSTALLER_DIR}/SpaceVisualiser.iss
  COMMAND ${CMAKE_COMMAND} -E echo
          "Made ${PROJECT_BINARY_DIR}/SpaceVisualiser-${PROJECT_VERSION}-${SV_INSTALLER_ARCH}-Setup.exe"
  COMMENT "Making the Space Visualiser installer (${SV_INSTALLER_ARCH})"
  VERBATIM
)
add_dependencies(package SV SVRuntimeDlls)
