# Whether a data folder is there to be packaged. Used on macOS and Linux when configuring, and again
# when the package is made (the folders may have been emptied or removed since).
#
#   sv_data_problem(<out> <variable's name> <folder>)
#
# sets <out> to what is wrong with the folder, or to an empty string. A folder that only has the
# metadata macOS and Windows Explorer leave behind counts as empty.
function(sv_data_problem OUT NAME DIR)
  set(PROBLEM "")
  if(NOT IS_DIRECTORY "${DIR}")
    set(PROBLEM "${NAME} (\"${DIR}\") is not a folder.")
  else()
    file(GLOB_RECURSE FILES LIST_DIRECTORIES false "${DIR}/*")
    list(FILTER FILES EXCLUDE REGEX "/(\\.DS_Store|\\._[^/]*|Thumbs\\.db|desktop\\.ini)$")
    if(NOT FILES)
      set(PROBLEM "${NAME} (\"${DIR}\") has no files in it.")
    endif()
  endif()
  set(${OUT} "${PROBLEM}" PARENT_SCOPE)
endfunction()
