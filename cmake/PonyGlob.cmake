include_guard(GLOBAL)

# Recursively glob files for use as make prerequisites, dropping any whose path
# under the source directory holds a character that has no portable spelling in
# a Makefile prerequisite.
#
# The filter doesn't look at the source directory part of the path. The C
# sources' prerequisites already hold that part, so a source directory that
# make can't spell breaks the build anyway. On Windows, the ':' after the drive
# letter would otherwise make the filter drop every file.
#
# CMake writes such characters in a form GNU make accepts but OpenBSD's base
# make can't parse: a space or '#' comes out backslash-escaped, ':' and other
# make-special characters come out raw. A path holding one can't be a
# prerequisite at all.
#
# Dropping one changes nothing that gets built: these paths are only inputs,
# and what ponyc compiles comes from the source directory, not from this list
# -- so a dropped path just isn't an input, and a change to it triggers
# nothing. The paths this drops are test fixtures whose names carry such
# characters to exercise path handling. Do not use this to gather compile
# sources -- a dropped source would silently vanish from the build.
function(pony_prereq_glob out_var)
    file(GLOB_RECURSE _globbed CONFIGURE_DEPENDS ${ARGN})
    set(_found "")
    foreach(_f IN LISTS _globbed)
        file(RELATIVE_PATH _rel "${CMAKE_SOURCE_DIR}" "${_f}")
        if(NOT _rel MATCHES "[^A-Za-z0-9/._-]")
            list(APPEND _found "${_f}")
        endif()
    endforeach()
    set(${out_var} "${_found}" PARENT_SCOPE)
endfunction()
