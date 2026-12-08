# Space Visualiser's tests, built into build/SVTests
#
#   SVTests   runs every test (ctest --test-dir build), or those whose names have an argument in
#             them (build/SVTests/SVTests Orbit)
#
# They test what needs no window or graphics device: the orbits, the dates, the settings file,
# the search and the choice of texture files.

add_executable(SVTests
  Test.hpp
  main.cpp
  CatalogueTests.cpp
  DateTests.cpp
  EventTests.cpp
  OrbitTests.cpp
  ResolutionTests.cpp
  SearchTests.cpp
  SettingsTests.cpp
  SolarSystemTests.cpp
  TextureTests.cpp
)
target_link_libraries(SVTests PRIVATE SVLib)
sv_target_defaults(SVTests)
sv_copy_runtime_dlls(SVTests)

add_test(NAME SVTests COMMAND SVTests)
