# ctest wrapper: assert that the test wrappers read the test binary's exit
# status from lldb's output, including a negative status (issue #6884).
#
# Args (passed with -D): WORKDIR (a scratch dir the fixture is generated under);
# PONYC (the compiler, for the RunStdlibTest.cmake case); PONY_SSL_FLAG.

include(${CMAKE_CURRENT_LIST_DIR}/LldbExitStatus.cmake)

set(_failures "")

function(_expect_status name output expected)
    set(_rc "unchanged")
    pony_lldb_exit_status("${output}" _rc)
    if(NOT "${_rc}" STREQUAL "${expected}")
        set(_failures "${_failures}\n${name}: expected ${expected}, got ${_rc}"
            PARENT_SCOPE)
    endif()
endfunction()

_expect_status("negative status"
    "Process 1952 exited with status = -1 (0xffffffff)" "-1")
_expect_status("large negative status"
    "Process 7 exited with status = -1073741819 (0xc0000005)" "-1073741819")
_expect_status("zero status"
    "Process 7 exited with status = 0 (0x00000000)" "0")
_expect_status("positive status"
    "Process 7 exited with status = 1 (0x00000001)" "1")
_expect_status("no status line"
    "error: process launch failed" "unchanged")
_expect_status("binary printed a status line before lldb's"
    "Process 1 exited with status = 0\nProcess 7 exited with status = 1 (0x1)"
    "1")

set(_fixture "${WORKDIR}/test-wrapper-reads-lldb-status")
file(REMOVE_RECURSE "${_fixture}")
file(MAKE_DIRECTORY "${_fixture}")

# A trivial program for RunStdlibTest.cmake to compile before it runs the
# binary under the fake debugger.
file(WRITE "${_fixture}/program/main.pony"
    "actor Main\n  new create(env: Env) => None\n")

# Run a wrapper under a fake debugger that prints line on stdout (if not empty),
# as lldb does, and exits with fake_rc (0 or 1). The wrapper is RunTest.cmake,
# or RunStdlibTest.cmake when name starts with "stdlib-".
function(_expect_wrapper name line fake_rc expect_fail expect_text)
    set(_fake "${_fixture}/${name}.cmake")
    set(_script "")
    if(NOT "${line}" STREQUAL "")
        string(APPEND _script
            "execute_process(COMMAND \"\${CMAKE_COMMAND}\" -E echo \"${line}\")\n")
    endif()
    if(fake_rc EQUAL 1)
        string(APPEND _script "message(FATAL_ERROR \"fake debugger failed\")\n")
    endif()
    file(WRITE "${_fake}" "${_script}")

    # RunTest.cmake and RunStdlibTest.cmake split PONY_TEST_DEBUGGER with
    # UNIX_COMMAND rules, and a path can contain a space, so quote the paths.
    set(ENV{PONY_TEST_DEBUGGER} "\"${CMAKE_COMMAND}\" -P \"${_fake}\" --")
    if(name MATCHES "^stdlib-")
        set(_wrapper_args "-DPONYC=${PONYC}"
            "-DSTDLIB_SRC=${_fixture}/program" "-DWORKDIR=${_fixture}"
            "-DSOURCE_DIR=${_fixture}" "-DBUILD_NAME=${name}"
            "-DPONY_SSL_FLAG=${PONY_SSL_FLAG}"
            -P "${CMAKE_CURRENT_LIST_DIR}/RunStdlibTest.cmake")
    else()
        set(_wrapper_args "-DBIN=${_fixture}/no-such-binary"
            "-DWORKDIR=${_fixture}" -P "${CMAKE_CURRENT_LIST_DIR}/RunTest.cmake")
    endif()
    execute_process(
        COMMAND "${CMAKE_COMMAND}" ${_wrapper_args}
        WORKING_DIRECTORY "${_fixture}"
        RESULT_VARIABLE _rc
        OUTPUT_VARIABLE _out
        ERROR_VARIABLE _err)
    set(_output "${_out}${_err}")

    if(expect_fail)
        if(_rc EQUAL 0)
            set(_failures "${_failures}\n${name}: wrapper passed, expected it \
to fail\n${_output}" PARENT_SCOPE)
        elseif(NOT _output MATCHES "${expect_text}")
            set(_failures "${_failures}\n${name}: wrapper failed without \
'${expect_text}'\n${_output}" PARENT_SCOPE)
        endif()
    elseif(NOT _rc EQUAL 0)
        set(_failures "${_failures}\n${name}: wrapper failed, expected it to \
pass\n${_output}" PARENT_SCOPE)
    endif()
endfunction()

_expect_wrapper(negative
    "Process 1952 exited with status = -1 (0xffffffff)" 0 TRUE "\\(exit -1\\)")
_expect_wrapper(positive
    "Process 7 exited with status = 1 (0x00000001)" 0 TRUE "\\(exit 1\\)")
_expect_wrapper(zero
    "Process 7 exited with status = 0 (0x00000000)" 0 FALSE "")
# lldb itself can fail after the binary exited 0.
_expect_wrapper(zero-debugger-failed
    "Process 7 exited with status = 0 (0x00000000)" 1 FALSE "")
_expect_wrapper(no-line "" 0 FALSE "")
_expect_wrapper(no-line-debugger-failed "" 1 TRUE "\\(exit 1\\)")
_expect_wrapper(stdlib-negative
    "Process 1952 exited with status = -1 (0xffffffff)" 0 TRUE "\\(exit -1\\)")
_expect_wrapper(stdlib-zero
    "Process 7 exited with status = 0 (0x00000000)" 0 FALSE "")

unset(ENV{PONY_TEST_DEBUGGER})

if(NOT "${_failures}" STREQUAL "")
    message(FATAL_ERROR "lldb exit status checks failed:${_failures}")
endif()
