cmake_minimum_required(VERSION 3.25)

# ctest wrapper: compile every example under examples/ with the freshly built
# ponyc. Each example directory holding .pony files is compiled with
# `-s --checktree -o <dir> <dir>` plus any flags from the PONY_DEBUG and
# PONY_THIN_LTO environment variables. A directory inside an example is one of
# that example's packages, so it isn't compiled by itself. Directories whose
# path below examples/ contains "ffi-" link against a C library that the reader
# builds by hand, so they are only checked with `--pass verify`, which doesn't
# link. Every other example must have a .gitignore entry for its binary.
#
# Args (passed with -D): PONYC, EXAMPLES (the examples directory), WORKDIR (the
# output directory to run ponyc from), PONY_SSL_FLAG (the SSL -D flag for the
# net package, e.g. -Dopenssl_3.0.x; required — CMake fails if SSL is not found),
# PONY_SSL_LIB_DIR (directory containing the SSL/crypto libraries, added to
# PONYPATH so the linker can find them on platforms where SSL is not in a
# standard search path).

if(CMAKE_HOST_WIN32)
    set(_sep ";")
else()
    set(_sep ":")
endif()
if(DEFINED ENV{PONYPATH} AND NOT "$ENV{PONYPATH}" STREQUAL "")
    set(ENV{PONYPATH} "${WORKDIR}${_sep}$ENV{PONYPATH}")
else()
    set(ENV{PONYPATH} "${WORKDIR}")
endif()
if(PONY_SSL_LIB_DIR AND NOT "${PONY_SSL_LIB_DIR}" STREQUAL "")
    set(ENV{PONYPATH} "$ENV{PONYPATH}${_sep}${PONY_SSL_LIB_DIR}")
endif()

# Every directory with .pony files, except examples/ itself, is a package.
file(GLOB_RECURSE _pony_files "${EXAMPLES}/*.pony")
set(_dirs "")
foreach(_f ${_pony_files})
    get_filename_component(_d "${_f}" DIRECTORY)
    list(APPEND _dirs "${_d}")
endforeach()
list(REMOVE_DUPLICATES _dirs)
list(SORT _dirs)

foreach(_d ${_dirs})
    if(_d STREQUAL "${EXAMPLES}")
        continue()
    endif()
    set(_in_example FALSE)
    get_filename_component(_parent "${_d}" DIRECTORY)
    while(NOT _parent STREQUAL "${EXAMPLES}")
        if(_parent IN_LIST _dirs)
            set(_in_example TRUE)
            break()
        endif()
        get_filename_component(_parent "${_parent}" DIRECTORY)
    endwhile()
    if(_in_example)
        continue()
    endif()
    file(RELATIVE_PATH _rel "${EXAMPLES}" "${_d}")
    if(_rel MATCHES "ffi-")
        execute_process(
            COMMAND "${PONYC}" --checktree --pass verify "${_d}"
            WORKING_DIRECTORY "${WORKDIR}"
            RESULT_VARIABLE _rc)
        if(NOT _rc EQUAL 0)
            message(FATAL_ERROR "checking example ${_d} failed (exit ${_rc})")
        endif()
        continue()
    endif()
    # ponyc writes the binary into the example's directory (-o below).
    get_filename_component(_name "${_d}" NAME)
    set(_ignored FALSE)
    if(EXISTS "${_d}/.gitignore")
        file(STRINGS "${_d}/.gitignore" _lines)
        if("${_name}" IN_LIST _lines OR "/${_name}" IN_LIST _lines)
            set(_ignored TRUE)
        endif()
    endif()
    if(NOT _ignored)
        message(FATAL_ERROR
            "example ${_d}: .gitignore needs a line '${_name}' or '/${_name}'")
    endif()
    set(_example_args -s --checktree -o "${_d}" "${PONY_SSL_FLAG}")
    if(DEFINED ENV{PONY_DEBUG} AND "$ENV{PONY_DEBUG}" STREQUAL "1")
        list(PREPEND _example_args -d)
    endif()
    if(DEFINED ENV{PONY_THIN_LTO} AND "$ENV{PONY_THIN_LTO}" STREQUAL "1")
        list(APPEND _example_args --thin-lto)
    endif()
    execute_process(
        COMMAND "${PONYC}" ${_example_args} "${_d}"
        WORKING_DIRECTORY "${WORKDIR}"
        RESULT_VARIABLE _rc)
    if(NOT _rc EQUAL 0)
        message(FATAL_ERROR "compiling example ${_d} failed (exit ${_rc})")
    endif()
endforeach()
