cmake_minimum_required(VERSION 3.25)

# ctest wrapper: check how the build gives an AddressSanitizer ponyc its
# ASAN_OPTIONS defaults. The checks need no AddressSanitizer build: the
# wrappers run `cmake -P` probes in place of ponyc.
#
# Args (passed with -D): WORKDIR (a scratch dir the fixture is generated under).

include(${CMAKE_CURRENT_LIST_DIR}/AsanOptions.cmake)

set(_fixture "${WORKDIR}/asan-options-check")
file(REMOVE_RECURSE "${_fixture}")
file(MAKE_DIRECTORY "${_fixture}")
set(_failures "")

function(fail _case _text)
    set(_failures "${_failures}\n--- ${_case}: ${_text}" PARENT_SCOPE)
endfunction()

# The defaults go first and the caller's value last, so the caller's value
# wins: AddressSanitizer uses the last value of an option.
unset(ENV{ASAN_OPTIONS})
pony_prepend_asan_options("a=1:b=2")
if(NOT "$ENV{ASAN_OPTIONS}" STREQUAL "a=1:b=2")
    fail(unset "expected 'a=1:b=2', got '$ENV{ASAN_OPTIONS}'")
endif()

set(ENV{ASAN_OPTIONS} "a=0")
pony_prepend_asan_options("a=1:b=2")
if(NOT "$ENV{ASAN_OPTIONS}" STREQUAL "a=1:b=2:a=0")
    fail(set "expected 'a=1:b=2:a=0', got '$ENV{ASAN_OPTIONS}'")
endif()

# A probe that records the ASAN_OPTIONS and the arguments it was started with,
# and fails when its first argument is "fail".
set(_probe "${_fixture}/probe.cmake")
set(_record "${_fixture}/record.txt")
file(WRITE "${_probe}" "
set(_args \"\")
set(_seen FALSE)
math(EXPR _last \"\${CMAKE_ARGC} - 1\")
foreach(_i RANGE \${_last})
    if(_seen)
        list(APPEND _args \"\${CMAKE_ARGV\${_i}}\")
    elseif(\"\${CMAKE_ARGV\${_i}}\" STREQUAL \"--\")
        set(_seen TRUE)
    endif()
endforeach()
file(WRITE \"${_record}\" \"\$ENV{ASAN_OPTIONS}|\${_args}\")
if(\"\${_args}\" MATCHES \"^fail\")
    message(FATAL_ERROR \"probe asked to fail\")
endif()
")

# RunWithAsanOptions.cmake prepends the defaults and runs the command after
# "--" with its arguments intact.
set(ENV{ASAN_OPTIONS} "a=0")
file(REMOVE "${_record}")
execute_process(
    COMMAND "${CMAKE_COMMAND}" -DASAN_DEFAULT_OPTIONS=a=1
        -P "${CMAKE_CURRENT_LIST_DIR}/RunWithAsanOptions.cmake"
        -- "${CMAKE_COMMAND}" -P "${_probe}" -- "one arg" two
    RESULT_VARIABLE _rc
    OUTPUT_VARIABLE _out
    ERROR_VARIABLE _err)
if(EXISTS "${_record}")
    file(READ "${_record}" _seen)
else()
    set(_seen "")
endif()
if(NOT _rc EQUAL 0)
    fail(run "the wrapper exited with ${_rc}:\n${_out}${_err}")
elseif(NOT "${_seen}" STREQUAL "a=1:a=0|one arg;two")
    fail(run "expected 'a=1:a=0|one arg;two', got '${_seen}'")
endif()

# A command that fails makes the wrapper fail.
execute_process(
    COMMAND "${CMAKE_COMMAND}" -DASAN_DEFAULT_OPTIONS=a=1
        -P "${CMAKE_CURRENT_LIST_DIR}/RunWithAsanOptions.cmake"
        -- "${CMAKE_COMMAND}" -P "${_probe}" -- fail
    RESULT_VARIABLE _rc
    OUTPUT_QUIET ERROR_QUIET)
if(_rc EQUAL 0)
    fail(run-fails "the wrapper exited 0 for a failing command")
endif()

# BuildPonyBinary.cmake prepends the defaults only when it is given some.
file(WRITE "${_fixture}/args.txt" "-P\n${_probe}\n--\nbuilt\n")
foreach(_case "with defaults|a=1|a=1:a=0|built" "without defaults||a=0|built")
    string(REPLACE "|" ";" _parts "${_case}")
    list(GET _parts 0 _name)
    list(GET _parts 1 _defaults)
    list(GET _parts 2 _expected_options)
    list(GET _parts 3 _expected_args)
    set(ENV{ASAN_OPTIONS} "a=0")
    unset(ENV{PONY_DEBUG})
    unset(ENV{PONY_THIN_LTO})
    file(REMOVE "${_record}")
    execute_process(
        COMMAND "${CMAKE_COMMAND}" -DPONYC=${CMAKE_COMMAND}
            -DARGSFILE=${_fixture}/args.txt
            -DASAN_DEFAULT_OPTIONS=${_defaults}
            -P "${CMAKE_CURRENT_LIST_DIR}/BuildPonyBinary.cmake"
        RESULT_VARIABLE _rc
        OUTPUT_VARIABLE _out
        ERROR_VARIABLE _err)
    if(EXISTS "${_record}")
        file(READ "${_record}" _seen)
    else()
        set(_seen "")
    endif()
    if(NOT _rc EQUAL 0)
        fail("${_name}" "BuildPonyBinary.cmake exited with ${_rc}:\n${_out}${_err}")
    elseif(NOT "${_seen}" STREQUAL "${_expected_options}|${_expected_args}")
        fail("${_name}"
            "expected '${_expected_options}|${_expected_args}', got '${_seen}'")
    endif()
endforeach()

if(NOT _failures STREQUAL "")
    message(FATAL_ERROR "ASAN_OPTIONS wrapper check failed:${_failures}")
endif()
