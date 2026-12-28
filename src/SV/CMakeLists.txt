# Space Visualiser, built into build/SV
#
#   SVLib   everything but main(): what the executables below and the tests (src/SVTests) link
#   SV      plain executable (default build; on Windows with the Space Visualiser icon)
#   SVApp   macOS only: "Space Visualiser.app" with the Space Visualiser icon and libDahlia embedded
#           (cmake --build build --target SVApp)

set(SV_SHADER_DIR ${PROJECT_SOURCE_DIR}/Shaders)
set(SV_ICON_DIR ${PROJECT_SOURCE_DIR}/Icons)
set(SV_FONT_DIR ${PROJECT_SOURCE_DIR}/Fonts)

# ---- SVLib ----------------------------------------------------------------------------------------
add_library(SVLib STATIC
  Application/Application.cpp
  Application/Application.hpp
  Application/ApplicationInternal.hpp
  Application/DebugHooks.cpp
  Application/DebugHooks.hpp
  Application/StartupHooks.cpp
  Application/Persistence.cpp
  Application/Scenes/TestScenes.cpp
  Application/UI/About.cpp
  Application/UI/Browse.cpp
  Application/UI/Developer.cpp
  Application/UI/Events.cpp
  Application/UI/Hud.cpp
  Application/UI/HudInternal.hpp
  Application/UI/InfoCard.cpp
  Application/UI/Labels.cpp
  Application/UI/LayerBar.cpp
  Application/UI/Picking.cpp
  Application/UI/SettingsDrawer.cpp
  Application/UI/TimeBar.cpp
  Application/UI/Tonight.cpp
  Application/UI/TopBar.cpp
  Application/UI/Tours.cpp
  Application/Settings.cpp
  Application/Settings.hpp
  Application/SplashScreen.cpp
  Application/SplashScreen.hpp
  Atmosphere/Atmosphere.cpp
  Atmosphere/Atmosphere.hpp
  Atmosphere/AtmospherePrecomputer.cpp
  Atmosphere/AtmospherePrecomputer.hpp
  Graphics/AsyncTexture.cpp
  Graphics/AsyncTexture.hpp
  Graphics/BloomCompositor.cpp
  Graphics/BloomCompositor.hpp
  Graphics/DisplaySettings.hpp
  Graphics/ModalPipeline.cpp
  Graphics/ModalPipeline.hpp
  Graphics/Profiler.cpp
  Graphics/AdaptiveResolution.cpp
  Graphics/Profiler.hpp
  Graphics/NoiseVolume.cpp
  Graphics/NoiseVolume.hpp
  Graphics/Resolutions.cpp
  Graphics/Resolutions.hpp
  Graphics/SceneContext.hpp
  Graphics/ShaderSources.cpp
  Graphics/ShaderSources.hpp
  Graphics/TemporalAccumulator.cpp
  Graphics/TemporalAccumulator.hpp
  Platform/Trackpad.hpp
  Scene/Transformation.hpp
  Universe/Catalogue.cpp
  Universe/Catalogue.hpp
  Universe/CatalogueCompactObjects.cpp
  Universe/CatalogueGalaxies.cpp
  Universe/CatalogueLoading.hpp
  Universe/CatalogueNebulae.cpp
  Universe/CatalogueSmallBodies.cpp
  Universe/CatalogueStars.cpp
  Universe/CelestrialBody.hpp
  Universe/Comet.cpp
  Universe/Comet.hpp
  Universe/CompactObject.cpp
  Universe/CompactObject.hpp
  Universe/Coordinates.hpp
  Universe/Events.cpp
  Universe/Events.hpp
  Universe/Exoplanets.cpp
  Universe/Exoplanets.hpp
  Universe/Galaxy.cpp
  Universe/Galaxy.hpp
  Universe/JupiterClouds.cpp
  Universe/JupiterClouds.hpp
  Universe/Moon.cpp
  Universe/Moon.hpp
  Universe/MoonData.cpp
  Universe/MoonData.hpp
  Universe/Nebula.cpp
  Universe/Nebula.hpp
  Universe/OrbitLines.cpp
  Universe/OrbitLines.hpp
  Universe/Planet.cpp
  Universe/Planet.hpp
  Universe/PlanetarySystem.cpp
  Universe/PlanetarySystem.hpp
  Universe/Rings.cpp
  Universe/Rings.hpp
  Universe/Satellite.cpp
  Universe/Satellite.hpp
  Universe/SkyLines.cpp
  Universe/SkyLines.hpp
  Universe/Sgp4.cpp
  Universe/Sgp4.hpp
  Universe/SmallBodies.cpp
  Universe/SmallBodies.hpp
  Universe/SolarSystem.cpp
  Universe/Spacecraft.cpp
  Universe/Spacecraft.hpp
  Universe/SpacecraftData.cpp
  Universe/SpacecraftData.hpp
  Universe/SolarSystem.hpp
  Universe/Star.cpp
  Universe/Star.hpp
  Universe/StarSystem.cpp
  Universe/StarSystem.hpp
  Universe/TidalDisruption.cpp
  Universe/TidalDisruption.hpp
  Universe/UniverseRenderer.cpp
  Universe/UniverseRenderer.hpp
  Universe/Visibility.cpp
  Universe/Visibility.hpp
  UI/Icons.hpp
  UI/Search.cpp
  UI/Search.hpp
  UI/Theme.cpp
  UI/Theme.hpp
  UI/Widgets.cpp
  UI/Widgets.hpp
)

# Trackpad scrolling and pinch gestures (AppKit)
if(APPLE)
  target_sources(SVLib PRIVATE Platform/Trackpad.mm)
  set_source_files_properties(Platform/Trackpad.mm PROPERTIES COMPILE_OPTIONS -fobjc-arc)
  target_link_libraries(SVLib PUBLIC $<LINK_LIBRARY:FRAMEWORK,AppKit>)
endif()

# Shaders are compiled to SPIR-V at build time and embedded (see Graphics/ShaderSources.cpp)
dahlia_compile_shaders(SVLib
  INCLUDE_DIRS ${SV_SHADER_DIR}/Include
  SOURCES
    ${SV_SHADER_DIR}/Grid.vert
    ${SV_SHADER_DIR}/Grid.frag
    ${SV_SHADER_DIR}/Star.vert
    ${SV_SHADER_DIR}/Star.frag
    ${SV_SHADER_DIR}/Corona.vert
    ${SV_SHADER_DIR}/Corona.frag
    ${SV_SHADER_DIR}/Flare.vert
    ${SV_SHADER_DIR}/Flare.frag
    ${SV_SHADER_DIR}/Rings.vert
    ${SV_SHADER_DIR}/Rings.frag
    ${SV_SHADER_DIR}/Planet.vert
    ${SV_SHADER_DIR}/Planet.frag
    ${SV_SHADER_DIR}/JupiterWind.frag
    ${SV_SHADER_DIR}/JupiterStep.frag
    ${SV_SHADER_DIR}/JupiterColour.frag
    ${SV_SHADER_DIR}/JupiterDownsample.frag
    ${SV_SHADER_DIR}/GalaxyGlow.vert
    ${SV_SHADER_DIR}/GalaxyGlow.frag
    ${SV_SHADER_DIR}/GalaxyGlowSky.frag
    ${SV_SHADER_DIR}/GalaxyGlowCached.frag
    ${SV_SHADER_DIR}/GalaxyStars.vert
    ${SV_SHADER_DIR}/GalaxyStars.frag
    ${SV_SHADER_DIR}/GalaxyStarsExtinction.frag
    ${SV_SHADER_DIR}/GalaxyComposite.frag
    ${SV_SHADER_DIR}/CompactObject.frag
    ${SV_SHADER_DIR}/SkyBake.frag
    ${SV_SHADER_DIR}/Nebula.frag
    ${SV_SHADER_DIR}/NebulaLight.frag
    ${SV_SHADER_DIR}/StarSystem.frag
    ${SV_SHADER_DIR}/BloomComposite.frag
    ${SV_SHADER_DIR}/BloomDownsample.frag
    ${SV_SHADER_DIR}/BloomBlur.frag
    ${SV_SHADER_DIR}/UniversePoints.vert
    ${SV_SHADER_DIR}/UniversePoints.frag
    ${SV_SHADER_DIR}/UniverseSprites.vert
    ${SV_SHADER_DIR}/UniverseSprites.frag
    ${SV_SHADER_DIR}/Orbit.vert
    ${SV_SHADER_DIR}/Orbit.frag
    ${SV_SHADER_DIR}/Trajectory.vert
    ${SV_SHADER_DIR}/Trajectory.frag
    ${SV_SHADER_DIR}/TrajectoryNear.vert
    ${SV_SHADER_DIR}/SmallBodies.vert
    ${SV_SHADER_DIR}/SmallBodies.frag
    ${SV_SHADER_DIR}/Comet.vert
    ${SV_SHADER_DIR}/Comet.frag
    ${SV_SHADER_DIR}/CometNucleus.frag
    ${SV_SHADER_DIR}/UniverseClusters.vert
    ${SV_SHADER_DIR}/UniverseClusters.frag
    ${SV_SHADER_DIR}/ClusterStars.vert
    ${SV_SHADER_DIR}/SkyLines.vert
    ${SV_SHADER_DIR}/SkyLines.frag
    ${SV_SHADER_DIR}/ExposureMeter.frag
    ${SV_SHADER_DIR}/Temporal.frag
    ${SV_SHADER_DIR}/Exoplanet.vert
    ${SV_SHADER_DIR}/Exoplanet.frag
    ${SV_SHADER_DIR}/Precompute/Fullscreen.vert
    ${SV_SHADER_DIR}/Precompute/Transmittance.frag
    ${SV_SHADER_DIR}/Precompute/DirectIrradiance.frag
    ${SV_SHADER_DIR}/Precompute/SingleScattering.frag
    ${SV_SHADER_DIR}/Precompute/ScatteringDensity.frag
    ${SV_SHADER_DIR}/Precompute/IndirectIrradiance.frag
    ${SV_SHADER_DIR}/Precompute/MultipleScattering.frag
)

# The splash screen's icon (see Application/SplashScreen.cpp), and the interface's fonts (see
# UI/Theme.cpp; Scripts/MakeFonts.sh makes them), and the credits (see Application/UI/About.cpp)
sv_embed_files(SVLib
  "${SV_ICON_DIR}/SpaceVisualiser Icon.png"
  "${SV_FONT_DIR}/Inter-Regular.ttf"
  "${SV_FONT_DIR}/Inter-SemiBold.ttf"
  "${SV_FONT_DIR}/Lucide.ttf"
  "${PROJECT_SOURCE_DIR}/credits.txt"
)

target_include_directories(SVLib PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_compile_definitions(SVLib PRIVATE
  SV_VERSION="${PROJECT_VERSION}"
  SV_DEFAULT_DATA_DIR="${SV_DATA_DIR}"
  SV_DEFAULT_CATALOGUE_DIR="${SV_CATALOGUE_DIR}"
)

#   sv_target_defaults(<target>): the warnings and language settings of Space Visualiser's targets.
#   The language, runtime and MSVC settings are those Dahlia builds with (its
#   dahlia_target_defaults, which the installed package does not provide).
function(sv_target_defaults TARGET)
  set_target_properties(${TARGET} PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF
    # The same C++ runtime as Dahlia.dll
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL"
  )
  if(APPLE)
    set_target_properties(${TARGET} PROPERTIES
      OBJCXX_STANDARD 20
      OBJCXX_STANDARD_REQUIRED ON
      OBJCXX_EXTENSIONS OFF
    )
  endif()
  target_compile_definitions(${TARGET} PRIVATE
    $<$<CONFIG:Debug>:CONFIG_DEBUG>
    $<$<CONFIG:Release>:CONFIG_RELEASE>
  )
  target_compile_options(${TARGET} PRIVATE
    # By command line style rather than compiler: clang-cl (Clang with MSVC style options) reads
    # -Wall as -Weverything, and takes /W4 (its -Wall -Wextra) as cl does
    $<$<STREQUAL:${CMAKE_CXX_COMPILER_FRONTEND_VARIANT},GNU>:-Wall -Wextra>
    $<$<STREQUAL:${CMAKE_CXX_COMPILER_FRONTEND_VARIANT},MSVC>:/W4>
  )
  if(MSVC)
    # UTF-8 sources, a correct __cplusplus and the standard conforming preprocessor
    target_compile_options(${TARGET} PRIVATE
      $<$<COMPILE_LANGUAGE:C,CXX>:/utf-8>
      "$<$<COMPILE_LANGUAGE:CXX>:/Zc:__cplusplus;/permissive->"
      # clang-cl's preprocessor already conforms, and it ignores this option with a warning
      $<$<COMPILE_LANG_AND_ID:CXX,MSVC>:/Zc:preprocessor>
      # C4251/C4275: Dahlia's exported classes have STL members and bases. Space Visualiser and
      # Dahlia use the same compiler and runtime, so this is safe.
      "$<$<COMPILE_LANGUAGE:CXX>:/wd4251;/wd4275>"
    )
    target_compile_definitions(${TARGET} PRIVATE
      NOMINMAX
      WIN32_LEAN_AND_MEAN
      _CRT_SECURE_NO_WARNINGS
    )
  endif()
endfunction()
sv_target_defaults(SVLib)

# Dahlia's public headers bring in glm and ImGui. ImGui is linked here too as the app calls it
# directly (the context is shared with Dahlia, see GRAPHICS_APP_INIT_IMGUI_CTX).
target_link_libraries(SVLib PUBLIC
  Dahlia::Dahlia
  Dahlia::ImGui
  Dahlia::DahliaTools
)

#   sv_copy_runtime_dlls(<target> [MESA])
#
#   Windows has no rpath: copies <target>'s runtime DLLs (Dahlia.dll) next to it. With MESA and
#   SV_USE_MESA, Mesa's DLLs are copied too; its opengl32.dll then replaces the system one, so
#   OpenGL runs on llvmpipe. Without SV_USE_MESA, a previously copied opengl32.dll is removed.
#
#   This is an always-run target rather than a POST_BUILD step: Ninja doesn't relink the executable
#   when only Dahlia.dll changes (a reinstalled Dahlia), so a POST_BUILD copy would keep the old one.
function(sv_copy_runtime_dlls TARGET)
  if(NOT WIN32)
    return()
  endif()
  cmake_parse_arguments(PARSE_ARGV 1 ARG "MESA" "" "")
  set(MESA_DLLS)
  set(REMOVE_MESA_GL ${CMAKE_COMMAND} -E true)
  if(ARG_MESA)
    if(SV_USE_MESA)
      file(GLOB MESA_DLLS ${SV_MESA_DIR}/bin/*.dll)
      # Keep the system Vulkan loader; lavapipe is found through VK_ADD_DRIVER_FILES
      list(FILTER MESA_DLLS EXCLUDE REGEX "/vulkan-1\\.dll$")
    else()
      set(REMOVE_MESA_GL ${CMAKE_COMMAND} -E rm -f $<TARGET_FILE_DIR:${TARGET}>/opengl32.dll)
    endif()
  endif()
  add_custom_target(${TARGET}RuntimeDlls ALL
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_RUNTIME_DLLS:${TARGET}> ${MESA_DLLS} $<TARGET_FILE_DIR:${TARGET}>
    COMMAND ${REMOVE_MESA_GL}
    COMMENT "Copying ${TARGET}'s runtime DLLs"
    COMMAND_EXPAND_LISTS
    VERBATIM
  )
  add_dependencies(${TARGET}RuntimeDlls ${TARGET})
endfunction()

#   sv_add_executable(<target> [add_executable options and extra sources...])
function(sv_add_executable TARGET)
  add_executable(${TARGET} ${ARGN} main.cpp)
  target_link_libraries(${TARGET} PRIVATE SVLib)
  sv_target_defaults(${TARGET})
endfunction()

# ---- SV -------------------------------------------------------------------------------------------
sv_add_executable(SV)
sv_copy_runtime_dlls(SV MESA)

if(WIN32)
  # The executable's icon, also used by GLFW for the window (Platform/SV.rc; Scripts/MakeIco.ps1
  # makes Icons/SpaceVisualiser.ico)
  target_sources(SV PRIVATE Platform/SV.rc)
  set_source_files_properties(Platform/SV.rc PROPERTIES
    INCLUDE_DIRECTORIES ${SV_ICON_DIR}
    OBJECT_DEPENDS ${SV_ICON_DIR}/SpaceVisualiser.ico
  )
endif()

# ---- Space Visualiser.app -------------------------------------------------------------------------
if(APPLE)
  set(SV_APP_ICON ${SV_ICON_DIR}/SpaceVisualiser.icns)
  set_source_files_properties(${SV_APP_ICON} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)

  sv_add_executable(SVApp MACOSX_BUNDLE EXCLUDE_FROM_ALL ${SV_APP_ICON})
  set_target_properties(SVApp PROPERTIES
    OUTPUT_NAME "Space Visualiser"
    MACOSX_BUNDLE_INFO_PLIST ${PROJECT_SOURCE_DIR}/cmake/SVInfo.plist.in
    MACOSX_BUNDLE_BUNDLE_NAME "Space Visualiser"
    MACOSX_BUNDLE_GUI_IDENTIFIER com.kingfishera.SpaceVisualiser
    MACOSX_BUNDLE_ICON_FILE SpaceVisualiser.icns
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION}
    MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
    # Load libDahlia from the bundle's Frameworks folder rather than the build tree
    BUILD_WITH_INSTALL_RPATH ON
    INSTALL_RPATH @executable_path/../Frameworks
  )

  set(SV_BUNDLE_FRAMEWORKS $<TARGET_BUNDLE_CONTENT_DIR:SVApp>/Frameworks)
  set(SV_BUNDLE_RESOURCES $<TARGET_BUNDLE_CONTENT_DIR:SVApp>/Resources)
  set(SV_BUNDLE_DATA_COMMANDS "")
  if(SV_BUNDLE_DATA)
    # Found at runtime by main.cpp (UseBundledData)
    set(SV_BUNDLE_DATA_COMMANDS
      # (Without the images there are compressed versions of)
      COMMAND ${CMAKE_COMMAND} -DFROM=${SV_DATA_DIR} -DTO=${SV_BUNDLE_RESOURCES}/Textures
              -P ${PROJECT_SOURCE_DIR}/cmake/SVCopyTextures.cmake
      COMMAND ${CMAKE_COMMAND} -E copy_directory ${SV_CATALOGUE_DIR} ${SV_BUNDLE_RESOURCES}/Catalogues)
  endif()
  add_custom_command(TARGET SVApp POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory ${SV_BUNDLE_FRAMEWORKS}
    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:Dahlia::Dahlia> ${SV_BUNDLE_FRAMEWORKS}
    # The libraries libDahlia and SV load from Homebrew, into Frameworks too
    COMMAND ${CMAKE_COMMAND} -DBUNDLE=$<TARGET_BUNDLE_DIR:SVApp> -P ${PROJECT_SOURCE_DIR}/cmake/BundleDylibs.cmake
    ${SV_BUNDLE_DATA_COMMANDS}
    # Ad-hoc sign the bundle so its contents (Info.plist, icon, embedded libraries) are sealed
    COMMAND codesign --force --sign - $<TARGET_BUNDLE_DIR:SVApp>
    VERBATIM
  )
endif()
