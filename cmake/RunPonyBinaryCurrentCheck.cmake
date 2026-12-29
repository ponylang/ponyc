# ctest wrapper: check CheckPonyBinaryCurrent.cmake against a fake binary and
# fake inputs. Each case passes when the script's exit status is the one
# expected and, for a run that must fail, its output matches every regex given.
#
# Args (passed with -D): WORKDIR (a scratch directory), SOURCE_DIR (the repo
# root), TOOL_INPUTS and TEST_INPUTS (generated input lists for a tool and
# a tool test).

foreach(_manifest IN ITEMS "${TOOL_INPUTS}" "${TEST_INPUTS}")
    file(STRINGS "${_manifest}" _sources ENCODING UTF-8)
    foreach(_package IN ITEMS builtin collections)
        set(_matches "${_sources}")
        list(FILTER _matches INCLUDE REGEX "/packages/${_package}/[^/]+[.]pony$")
        if(NOT _matches)
            message(SEND_ERROR "${_manifest} has no source from ${_package}")
        endif()
    endforeach()
endforeach()

# The directory name is non-ASCII, so a check that doesn't read the inputs file
# as UTF-8 fails.
set(_dir "${WORKDIR}/pony-binary-current-check/é")
file(REMOVE_RECURSE "${WORKDIR}/pony-binary-current-check")
file(MAKE_DIRECTORY "${_dir}")
set(_exe "${_dir}/tool-tests-binary")
set(_input "${_dir}/input.pony")
set(_other "${_dir}/other-input")
set(_missing "${_dir}/no-such-input.pony")
set(_inputs "${_dir}/inputs.txt")
file(WRITE "${_inputs}" "${_exe}\n${_input}\n${_other}\n")

set(_failures "")

# _check(<case name> <extra -D arguments> PASS|FAIL [<regex>...])
function(_check name extra expect)
    execute_process(
        COMMAND ${CMAKE_COMMAND} -DINPUTS_FILE=${_inputs} -DTARGET=a-tool-tests
            -DAGGREGATE=all-tool-tests -DBUILD_DIR=/the/build/dir ${extra}
            -P ${SOURCE_DIR}/cmake/CheckPonyBinaryCurrent.cmake
        RESULT_VARIABLE _rc
        OUTPUT_VARIABLE _out
        ERROR_VARIABLE _err)
    # CMake wraps a long message across lines, so the output can hold a line
    # break where a regex holds a space.
    string(REGEX REPLACE "[ \t\r\n]+" " " _output "${_out}${_err}")
    set(_problems "")
    if(expect STREQUAL "PASS")
        if(NOT _rc EQUAL 0)
            string(APPEND _problems "\n${name}: expected a pass; exit ${_rc}\n${_output}")
        endif()
    elseif(_rc EQUAL 0)
        string(APPEND _problems "\n${name}: expected a failure; it passed")
    else()
        foreach(_regex IN LISTS ARGN)
            if(NOT _output MATCHES "${_regex}")
                string(APPEND _problems "\n${name}: failed without '${_regex}'\n${_output}")
            endif()
        endforeach()
    endif()
    set(_failures "${_failures}${_problems}" PARENT_SCOPE)
endfunction()

set(_build "cmake --build \"/the/build/dir\"")
set(_names_targets "${_build} --target all-tool-tests" "${_build} --target a-tool-tests")

# Each step that orders two mtimes first waits 1.1 seconds, so the order
# doesn't depend on the filesystem's timestamp resolution.
file(WRITE "${_input}" "")
file(WRITE "${_other}" "")
_check(missing-binary "" FAIL "isn't built" ${_names_targets})
_check(names-the-config "-DCONFIG=Debug" FAIL
    "${_build} --config Debug --target all-tool-tests")
execute_process(COMMAND ${CMAKE_COMMAND} -E sleep 1.1)
file(WRITE "${_exe}" "")
_check(binary-newer-than-inputs "" PASS)
execute_process(COMMAND ${CMAKE_COMMAND} -E sleep 1.1)
file(TOUCH "${_other}")
_check(non-source-input-newer-than-binary "" FAIL "older than .*other-input")
execute_process(COMMAND ${CMAKE_COMMAND} -E sleep 1.1)
file(TOUCH "${_exe}")
execute_process(COMMAND ${CMAKE_COMMAND} -E sleep 1.1)
file(TOUCH "${_input}")
_check(input-newer-than-binary "" FAIL "older than .*input\\.pony"
    ${_names_targets})

# An input changed in the same second as the binary, a few milliseconds later.
# The kernel takes mtimes from a clock that can tick only every few
# milliseconds, so the script waits 50 ms before it touches the input. The
# script tries up to 11 times. It skips the case when no try gives both mtimes
# the same second with the input later, as on a filesystem without sub-second
# mtimes.
set(_same_second FALSE)
foreach(_try RANGE 10)
    file(TOUCH "${_exe}")
    execute_process(COMMAND ${CMAKE_COMMAND} -E sleep 0.05)
    file(TOUCH "${_input}")
    file(TIMESTAMP "${_exe}" _exe_s "%s")
    file(TIMESTAMP "${_input}" _input_s "%s")
    file(TIMESTAMP "${_exe}" _exe_us "%f")
    file(TIMESTAMP "${_input}" _input_us "%f")
    if(_exe_s EQUAL _input_s AND _input_us GREATER _exe_us)
        set(_same_second TRUE)
        break()
    endif()
endforeach()
if(_same_second)
    _check(input-newer-in-same-second "" FAIL "older than .*input\\.pony")
else()
    message(STATUS "Skipped input-newer-in-same-second: in 11 tries, the input "
        "never got a later mtime than the binary in the same second.")
endif()

execute_process(COMMAND ${CMAKE_COMMAND} -E sleep 1.1)
file(TOUCH "${_exe}")
file(APPEND "${_inputs}" "${_missing}\n")
_check(missing-input "" FAIL "no-such-input\\.pony.*doesn't exist"
    ${_names_targets})

if(NOT _failures STREQUAL "")
    message(FATAL_ERROR "CheckPonyBinaryCurrent.cmake checks failed:${_failures}")
endif()
