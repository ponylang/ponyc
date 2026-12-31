# ctest wrapper: run a test binary, optionally under a debugger for crash
# backtraces. The debugger command is an environment/CI concern -- this is only the
# generic "run under it if one is set" plumbing; the command itself is never baked
# in here.
#
# Args (passed with -D): BIN (the test binary), WORKDIR (working directory);
# ARGS (optional ;-separated extra args); GTEST (ON to add
# --gtest_throw_on_failure when a debugger is set, so a failed assertion aborts
# into the debugger); STACK_BYTES (optional stack size for the binary, or less if
# the hard limit is lower; ignored on Windows, where it's set at link time).
#
# Run-time knob from the environment (default: none, run the binary directly):
#   PONY_TEST_DEBUGGER  a debugger command, e.g. "lldb --batch ... --"

include(${CMAKE_CURRENT_LIST_DIR}/LldbExitStatus.cmake)

set(_run "${BIN}")
if(ARGS)
    list(APPEND _run ${ARGS})
endif()

set(_debugger FALSE)
if(DEFINED ENV{PONY_TEST_DEBUGGER} AND NOT "$ENV{PONY_TEST_DEBUGGER}" STREQUAL "")
    if(GTEST)
        list(APPEND _run --gtest_throw_on_failure)
    endif()
    separate_arguments(_dbg UNIX_COMMAND "$ENV{PONY_TEST_DEBUGGER}")
    set(_run ${_dbg} ${_run})
    set(_debugger TRUE)
endif()

# The compiler's checks recurse deeply, and sanitizers make the frames larger, so
# the usual 8 MB can be too small.
if(STACK_BYTES AND NOT WIN32)
    math(EXPR _stack_kb "${STACK_BYTES} / 1024")
    set(_run sh -c
        "ulimit -S -s ${_stack_kb} || ulimit -S -s $(ulimit -H -s) && exec \"$0\" \"$@\""
        ${_run})
endif()

# A debugger is instrumentation for a backtrace; it must not decide pass/fail.
# The pinned Windows lldb (.ci-scripts/windows-install-deps.ps1) can crash on
# its own exit with 0xc0000374 after the test binary exited cleanly, so its exit
# code is unreliable. Under a direct debugger, capture the output and take the
# binary's status from it. Without a debugger, or under run_under_debugger.py
# (which returns the binary's real exit code directly), stream the output live
# and use the returned exit code.
set(_parse_lldb_status FALSE)
if(_debugger AND NOT "$ENV{PONY_TEST_DEBUGGER}" MATCHES "run_under_debugger\\.py")
    set(_parse_lldb_status TRUE)
endif()
if(_parse_lldb_status)
    execute_process(COMMAND ${_run} WORKING_DIRECTORY "${WORKDIR}"
        OUTPUT_VARIABLE _out ERROR_VARIABLE _errout
        ECHO_OUTPUT_VARIABLE ECHO_ERROR_VARIABLE RESULT_VARIABLE _rc)
    pony_lldb_exit_status("${_out}${_errout}" _rc)
else()
    execute_process(COMMAND ${_run} WORKING_DIRECTORY "${WORKDIR}"
        RESULT_VARIABLE _rc)
endif()
if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "test failed: ${BIN} (exit ${_rc})")
endif()
