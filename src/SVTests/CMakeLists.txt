# Space Visualiser's tests, built into build/SVTests
#
#   SVTests   runs every test (ctest --test-dir build), or those whose names have an argument in
#             them (build/SVTests/SVTests Orbit)
#
# They test what needs no window or graphics device: the orbits, the dates, the settings file,
# the search, the choice of texture files and the atmosphere cache's keys and
# the satellites' orbits (SGP4) and
# the rise, transit and set times of what is in the sky, and the adaptive quality's steps,
# and the orbits of a disrupted star's debris, and Jupiter's winds and vortices.

add_executable(SVTests
  Test.hpp
  main.cpp
  AdaptiveResolutionTests.cpp
  AtmosphereTests.cpp
  CatalogueTests.cpp
  DateTests.cpp
  EventTests.cpp
  JupiterCloudsTests.cpp
  OrbitTests.cpp
  ResolutionTests.cpp
  SatelliteTests.cpp
  SearchTests.cpp
  SettingsTests.cpp
  SolarSystemTests.cpp
  TextureTests.cpp
  TidalDisruptionTests.cpp
  VisibilityTests.cpp
)
target_link_libraries(SVTests PRIVATE SVLib)
sv_target_defaults(SVTests)
sv_copy_runtime_dlls(SVTests)

add_test(NAME SVTests COMMAND SVTests)
