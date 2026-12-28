# Copies the planet textures for packages, leaving out what Space Visualiser wouldn't load: the JPEGs
# and PNGs with a DDS file of the same map beside them that is at least as large (versions of a map
# differ only in the size, such as "1536x768", in their path: see AsyncTexture.cpp's
# ResolveTexturePath), and the metadata macOS and Windows Explorer leave in folders.
#
#   sv_copy_textures(<from> <to>)
#
# or as a script: cmake -DFROM=<from> -DTO=<to> -P SVCopyTextures.cmake
#
# In an install script, <to> may be under CMAKE_INSTALL_PREFIX: DESTDIR is honoured.
function(sv_copy_textures FROM TO)
  file(GLOB_RECURSE FILES LIST_DIRECTORIES false RELATIVE "${FROM}" "${FROM}/*")
  list(FILTER FILES EXCLUDE REGEX "(^|/)(\\.DS_Store|\\._[^/]*|Thumbs\\.db|desktop\\.ini|[^/]*\\.part)$")

  # Each map's name (its path without the size and extension), and its largest DDS file
  foreach(PASS IN ITEMS FIND COPY)
    foreach(FILE IN LISTS FILES)
      string(REGEX REPLACE "\\.[^./]*$" "" STEM "${FILE}")
      string(REGEX REPLACE "[0-9]+x[0-9]+" "*" MAP "${STEM}")
      string(MD5 MAP "${MAP}")
      string(REGEX MATCHALL "[0-9]+x[0-9]+" SIZES "${STEM}")
      set(PIXELS 0)
      if(SIZES)
        list(GET SIZES -1 SIZE)
        string(REPLACE "x" "*" SIZE "${SIZE}")
        math(EXPR PIXELS "${SIZE}")
      endif()
      if(PASS STREQUAL "FIND")
        if(FILE MATCHES "\\.dds$" AND (NOT DEFINED LARGEST_${MAP} OR PIXELS GREATER LARGEST_${MAP}))
          set(LARGEST_${MAP} ${PIXELS})
        endif()
        continue()
      endif()

      get_filename_component(FOLDER "${FILE}" DIRECTORY)
      if(FILE MATCHES "\\.(jpg|png)$" AND DEFINED LARGEST_${MAP} AND NOT PIXELS GREATER LARGEST_${MAP})
        # (A copy made before the DDS file was)
        file(REMOVE "$ENV{DESTDIR}${TO}/${FILE}")
      else()
        file(INSTALL DESTINATION "${TO}/${FOLDER}" TYPE FILE MESSAGE_NEVER FILES "${FROM}/${FILE}")
      endif()
    endforeach()
  endforeach()
endfunction()

if(CMAKE_SCRIPT_MODE_FILE STREQUAL CMAKE_CURRENT_LIST_FILE)
  if(NOT FROM OR NOT TO)
    message(FATAL_ERROR "Usage: cmake -DFROM=<textures> -DTO=<folder> -P SVCopyTextures.cmake")
  endif()
  get_filename_component(FROM "${FROM}" ABSOLUTE)
  get_filename_component(TO "${TO}" ABSOLUTE)
  sv_copy_textures("${FROM}" "${TO}")
endif()
