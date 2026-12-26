# Makes the Space Visualiser disk image: the package target on macOS (cmake/SVDmg.cmake) runs it
# after building Space Visualiser.app.
#
#   cmake -DAPP=<Space Visualiser.app> -DDATA_DIR=<textures> -DCATALOGUE_DIR=<catalogues>
#         -DSTAGE=<folder> -DDMG=<output .dmg> -DVOLUME_NAME=<name> -DDMGBUILD=<dmgbuild>
#         -DSETTINGS=<dmg_settings.py> -DBACKGROUND=<.tiff> -DICON=<.icns> -P SVMakeDmg.cmake
#
# Copies the app into STAGE, puts the textures and catalogues in its Resources folder (where
# main.cpp's UseBundledData finds them), signs it again (ad hoc) and makes the image with dmgbuild.

foreach(VAR IN ITEMS APP DATA_DIR CATALOGUE_DIR STAGE DMG VOLUME_NAME DMGBUILD SETTINGS BACKGROUND ICON)
  if(NOT DEFINED ${VAR} OR "${${VAR}}" STREQUAL "")
    message(FATAL_ERROR "SVMakeDmg: ${VAR} is not set")
  endif()
endforeach()

# Before anything is made: an image without the data must not be
include("${CMAKE_CURRENT_LIST_DIR}/SVDataCheck.cmake")
foreach(VAR IN ITEMS DATA_DIR CATALOGUE_DIR)
  sv_data_problem(PROBLEM ${VAR} "${${VAR}}")
  if(PROBLEM)
    message(FATAL_ERROR "SVMakeDmg: the app needs the textures and catalogues, but ${PROBLEM}")
  endif()
endforeach()

function(run)
  execute_process(COMMAND ${ARGN} RESULT_VARIABLE RESULT OUTPUT_VARIABLE OUTPUT ERROR_VARIABLE OUTPUT)
  if(NOT RESULT EQUAL 0)
    string(REPLACE ";" " " COMMAND "${ARGN}")
    message(FATAL_ERROR "SVMakeDmg: '${COMMAND}' failed:\n${OUTPUT}")
  endif()
endfunction()

get_filename_component(APP_NAME "${APP}" NAME)
set(STAGED_APP "${STAGE}/${APP_NAME}")
set(RESOURCES "${STAGED_APP}/Contents/Resources")

# ditto keeps the bundle's signatures, symlinks and extended attributes
file(REMOVE_RECURSE "${STAGE}")
file(MAKE_DIRECTORY "${STAGE}")
run(ditto "${APP}" "${STAGED_APP}")

# The textures and catalogues, whether or not SV_BUNDLE_DATA put them in the built app, without
# the folder metadata macOS leaves behind
message(STATUS "Copying the textures and catalogues into ${APP_NAME}")
foreach(PAIR IN ITEMS "DATA_DIR;Textures" "CATALOGUE_DIR;Catalogues")
  list(GET PAIR 0 SOURCE_VAR)
  list(GET PAIR 1 NAME)
  file(REMOVE_RECURSE "${RESOURCES}/${NAME}")
  file(COPY "${${SOURCE_VAR}}/" DESTINATION "${RESOURCES}/${NAME}"
    PATTERN ".DS_Store" EXCLUDE PATTERN "._*" EXCLUDE)
endforeach()

# Adding resources broke the bundle's seal
run(codesign --force --sign - "${STAGED_APP}")
run(codesign --verify --deep --strict "${STAGED_APP}")

message(STATUS "Making ${DMG}")
file(REMOVE "${DMG}")
run("${DMGBUILD}" -s "${SETTINGS}"
    -D "app=${STAGED_APP}" -D "background=${BACKGROUND}" -D "icon=${ICON}"
    "${VOLUME_NAME}" "${DMG}")
run(hdiutil verify -quiet "${DMG}")

# The app as it will be installed: still validly signed, and with the link to drag it onto
set(MOUNT "${STAGE}/Mount")
file(MAKE_DIRECTORY "${MOUNT}")
run(hdiutil attach -quiet -readonly -nobrowse -noautoopen -mountpoint "${MOUNT}" "${DMG}")
execute_process(COMMAND codesign --verify --deep --strict "${MOUNT}/${APP_NAME}"
  RESULT_VARIABLE SIGNED ERROR_VARIABLE SIGNATURE_ERROR)
if(IS_SYMLINK "${MOUNT}/Applications")
  file(READ_SYMLINK "${MOUNT}/Applications" APPLICATIONS_LINK)
endif()
run(hdiutil detach -quiet "${MOUNT}")
if(NOT SIGNED EQUAL 0)
  message(FATAL_ERROR "SVMakeDmg: ${APP_NAME} in ${DMG} is not validly signed:\n${SIGNATURE_ERROR}")
endif()
if(NOT APPLICATIONS_LINK STREQUAL "/Applications")
  message(FATAL_ERROR "SVMakeDmg: ${DMG} has no Applications link")
endif()
message(STATUS "Made ${DMG}")
