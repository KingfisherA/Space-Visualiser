# Makes a macOS app bundle self-contained: copies every library its executable and the libraries in
# its Frameworks folder load from outside the system (Homebrew's GLFW, GLEW, Boost, FreeType and
# their own dependencies) into Frameworks, points each reference at @rpath (the executable's rpath
# is @executable_path/../Frameworks), and ad-hoc signs the libraries it changed.
#
#   cmake -DBUNDLE=<path to .app> -P BundleDylibs.cmake

if(NOT BUNDLE OR NOT IS_DIRECTORY "${BUNDLE}")
  message(FATAL_ERROR "BundleDylibs: BUNDLE must name an app bundle")
endif()

set(FRAMEWORKS "${BUNDLE}/Contents/Frameworks")
file(MAKE_DIRECTORY "${FRAMEWORKS}")
file(GLOB EXECUTABLES "${BUNDLE}/Contents/MacOS/*")
file(GLOB EXISTING "${FRAMEWORKS}/*.dylib")
set(QUEUE ${EXECUTABLES} ${EXISTING})
set(DONE "")

# The libraries a binary loads, as its load commands name them
function(get_dependencies BINARY OUT)
  execute_process(COMMAND otool -L "${BINARY}" OUTPUT_VARIABLE LISTING RESULT_VARIABLE RESULT)
  if(NOT RESULT EQUAL 0)
    message(FATAL_ERROR "BundleDylibs: otool -L failed on ${BINARY}")
  endif()
  string(REPLACE "\n" ";" LINES "${LISTING}")
  list(REMOVE_AT LINES 0) # The binary's own name
  set(DEPENDENCIES "")
  foreach(LINE IN LISTS LINES)
    string(REGEX MATCH "^[ \t]+([^ ]+) \\(" MATCHED "${LINE}")
    if(MATCHED)
      list(APPEND DEPENDENCIES "${CMAKE_MATCH_1}")
    endif()
  endforeach()
  set(${OUT} ${DEPENDENCIES} PARENT_SCOPE)
endfunction()

while(QUEUE)
  list(POP_FRONT QUEUE BINARY)
  if(BINARY IN_LIST DONE)
    continue()
  endif()
  list(APPEND DONE "${BINARY}")
  get_filename_component(BINARY_NAME "${BINARY}" NAME)
  # Where the copied library came from, for its @loader_path references
  set(ORIGIN_DIR "")
  if(DEFINED ORIGIN_${BINARY_NAME})
    get_filename_component(ORIGIN_DIR "${ORIGIN_${BINARY_NAME}}" DIRECTORY)
  endif()

  get_dependencies("${BINARY}" DEPENDENCIES)
  set(CHANGED FALSE)

  # Absolute rpaths (libDahlia's /opt/homebrew/lib) are searched before the executable's, and would
  # load the system's copies of the bundled libraries where there are any
  execute_process(COMMAND otool -l "${BINARY}" OUTPUT_VARIABLE LOAD_COMMANDS)
  string(REGEX MATCHALL "cmd LC_RPATH\n[^\n]*\n *path ([^ ]+) " RPATH_COMMANDS "${LOAD_COMMANDS}")
  foreach(COMMAND IN LISTS RPATH_COMMANDS)
    string(REGEX REPLACE ".* path ([^ ]+) $" "\\1" RPATH "${COMMAND}")
    if(RPATH MATCHES "^/")
      execute_process(COMMAND install_name_tool -delete_rpath "${RPATH}" "${BINARY}" ERROR_QUIET)
      set(CHANGED TRUE)
    endif()
  endforeach()
  foreach(DEPENDENCY IN LISTS DEPENDENCIES)
    if(DEPENDENCY MATCHES "^/System/" OR DEPENDENCY MATCHES "^/usr/lib/")
      continue()
    endif()
    get_filename_component(NAME "${DEPENDENCY}" NAME)
    set(SOURCE "${DEPENDENCY}")
    if(DEPENDENCY MATCHES "^@rpath/")
      # Already in Frameworks, or (for a bundled library's own @rpath references, as Homebrew's
      # Brotli makes) beside the library it was copied from
      if(EXISTS "${FRAMEWORKS}/${NAME}")
        continue()
      endif()
      if(NOT ORIGIN_DIR OR NOT EXISTS "${ORIGIN_DIR}/${NAME}")
        message(FATAL_ERROR "BundleDylibs: ${BINARY_NAME} loads ${DEPENDENCY}, which can't be found")
      endif()
      set(SOURCE "${ORIGIN_DIR}/${NAME}")
    endif()
    if(DEPENDENCY MATCHES "^@loader_path/")
      string(REPLACE "@loader_path" "${ORIGIN_DIR}" SOURCE "${DEPENDENCY}")
    endif()
    if(NOT EXISTS "${SOURCE}")
      message(FATAL_ERROR "BundleDylibs: ${BINARY_NAME} loads ${DEPENDENCY}, which can't be found")
    endif()
    if(NOT EXISTS "${FRAMEWORKS}/${NAME}")
      file(REAL_PATH "${SOURCE}" REAL)
      file(COPY_FILE "${REAL}" "${FRAMEWORKS}/${NAME}")
      file(CHMOD "${FRAMEWORKS}/${NAME}" PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ)
      execute_process(COMMAND install_name_tool -id "@rpath/${NAME}" "${FRAMEWORKS}/${NAME}" ERROR_QUIET)
      set(ORIGIN_${NAME} "${REAL}")
      list(APPEND QUEUE "${FRAMEWORKS}/${NAME}")
      message(STATUS "BundleDylibs: bundled ${NAME}")
    endif()
    execute_process(COMMAND install_name_tool -change "${DEPENDENCY}" "@rpath/${NAME}" "${BINARY}" ERROR_QUIET)
    set(CHANGED TRUE)
  endforeach()

  if(CHANGED AND BINARY MATCHES "\\.dylib$")
    execute_process(COMMAND codesign --force --sign - "${BINARY}" OUTPUT_QUIET ERROR_QUIET)
  endif()
endwhile()

# Copied libraries that loaded nothing from outside were not signed above (they were signed by
# their builders, but install_name_tool -id invalidated it)
file(GLOB BUNDLED "${FRAMEWORKS}/*.dylib")
foreach(LIBRARY IN LISTS BUNDLED)
  execute_process(COMMAND codesign --force --sign - "${LIBRARY}" OUTPUT_QUIET ERROR_QUIET)
endforeach()
