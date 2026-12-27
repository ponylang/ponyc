# ctest wrapper: compile packages/stdlib with the freshly built ponyc and run the
# test binary, either as one program or, with PER_PACKAGE, one registered
# package at a time.
#
# Args (passed with -D): PONYC, STDLIB_SRC (packages/stdlib), WORKDIR (the output
# directory the binary is built into and run from), BUILD_NAME (the output binary
# name), PONY_SSL_FLAG (the SSL -D flag for the net package, e.g.
# -Dopenssl_3.0.x), PONY_SSL_LIB_DIR (directory containing the SSL/crypto
# libraries, added to PONYPATH so the linker can find them on platforms where SSL
# is not in a standard search path), SOURCE_DIR (the repo root, for copying test
# assets into WORKDIR), PER_PACKAGE (optional; ON compiles and runs each package
# that STDLIB_SRC/_test.pony registers as its own program, instead of
# STDLIB_SRC as one program).
#
# Run-time knobs read from the environment (set by the caller/CI, defaulted here):
#   PONY_DEBUG                 set to 1 to compile stdlib with -d
#   PONY_THIN_LTO              set to 1 to compile stdlib with --thin-lto
#   PONY_STDLIB_TEST_EXCLUDES  extra args appended, e.g. --exclude=net/Broadcast
#                              (default: none)
#   PONY_TEST_DEBUGGER         a debugger command to run the test binary under for
#                              crash backtraces, e.g. "lldb --batch ... --"
#                              (default: none; run the binary directly)

include(${CMAKE_CURRENT_LIST_DIR}/LldbExitStatus.cmake)

if(CMAKE_HOST_WIN32)
    set(_sep ";")
    set(_exe ".exe")
else()
    set(_sep ":")
    set(_exe "")
endif()
if(DEFINED ENV{PONYPATH} AND NOT "$ENV{PONYPATH}" STREQUAL "")
    set(ENV{PONYPATH} "${WORKDIR}${_sep}$ENV{PONYPATH}")
else()
    set(ENV{PONYPATH} "${WORKDIR}")
endif()
if(PONY_SSL_LIB_DIR AND NOT "${PONY_SSL_LIB_DIR}" STREQUAL "")
    set(ENV{PONYPATH} "$ENV{PONYPATH}${_sep}${PONY_SSL_LIB_DIR}")
endif()

set(_args -b "${BUILD_NAME}" --checktree "${PONY_SSL_FLAG}")
if(DEFINED ENV{PONY_DEBUG} AND "$ENV{PONY_DEBUG}" STREQUAL "1")
    list(PREPEND _args -d)
endif()
if(DEFINED ENV{PONY_THIN_LTO} AND "$ENV{PONY_THIN_LTO}" STREQUAL "1")
    list(APPEND _args --thin-lto)
endif()
if(NOT CMAKE_HOST_WIN32)
    list(APPEND _args --pic)
endif()

# Property test regression persistence: store regression files in the source
# tree so they can be committed, not in the build directory where make clean
# removes them.
set(ENV{PONYTEST_DB_DIR} "${SOURCE_DIR}/.ponytest/stdlib")

# SSL tests reference assets/cert.pem and assets/key.pem relative to the
# working directory. Copy the assets directory into WORKDIR so the test
# binary finds them.
if(SOURCE_DIR AND EXISTS "${SOURCE_DIR}/assets")
    file(COPY "${SOURCE_DIR}/assets" DESTINATION "${WORKDIR}")
endif()

# Compile the package at src into WORKDIR/BUILD_NAME. Set rc_var to ponyc's
# exit status.
function(_compile src rc_var)
    execute_process(
        COMMAND "${PONYC}" ${_args} "${src}"
        WORKING_DIRECTORY "${WORKDIR}"
        RESULT_VARIABLE _rc
        TIMEOUT 3600)
    set(${rc_var} "${_rc}" PARENT_SCOPE)
endfunction()

# Run WORKDIR/BUILD_NAME with the given extra arguments. Set rc_var to the test
# binary's exit status.
function(_run_tests rc_var)
    # ponyc names the binary ${BUILD_NAME}.exe on Windows. Run directly, the
    # Windows loader appends .exe; but a debugger (PONY_TEST_DEBUGGER, below)
    # gets the path as a literal argument and won't, so name the binary exactly.
    set(_run "${WORKDIR}/${BUILD_NAME}${_exe}" ${ARGN})
    if(DEFINED ENV{PONY_STDLIB_TEST_EXCLUDES} AND NOT "$ENV{PONY_STDLIB_TEST_EXCLUDES}" STREQUAL "")
        separate_arguments(_extra UNIX_COMMAND "$ENV{PONY_STDLIB_TEST_EXCLUDES}")
        list(APPEND _run ${_extra})
    endif()

    # Run under a debugger (for crash backtraces) if the caller/CI set one.
    set(_debugger FALSE)
    if(DEFINED ENV{PONY_TEST_DEBUGGER} AND NOT "$ENV{PONY_TEST_DEBUGGER}" STREQUAL "")
        separate_arguments(_dbg UNIX_COMMAND "$ENV{PONY_TEST_DEBUGGER}")
        set(_run ${_dbg} ${_run})
        set(_debugger TRUE)
    endif()
    message(STATUS "Running: ${_run}")

    # A debugger is instrumentation for a backtrace; it must not decide
    # pass/fail. The pinned Windows lldb (.ci-scripts/windows-install-deps.ps1)
    # can crash on its own exit with 0xc0000374 after the test binary exited
    # cleanly, so its exit code is unreliable. Under a direct debugger, capture
    # the output and take the binary's status from it. Without a debugger, or
    # under run_under_debugger.py (which returns the binary's real exit code
    # directly), stream output live and use the returned exit code.
    set(_parse_lldb_status FALSE)
    if(_debugger AND NOT "$ENV{PONY_TEST_DEBUGGER}" MATCHES "run_under_debugger\\.py")
        set(_parse_lldb_status TRUE)
    endif()
    if(_parse_lldb_status)
        execute_process(
            COMMAND ${_run}
            WORKING_DIRECTORY "${WORKDIR}"
            OUTPUT_VARIABLE _out ERROR_VARIABLE _errout
            ECHO_OUTPUT_VARIABLE ECHO_ERROR_VARIABLE
            RESULT_VARIABLE _rc
            TIMEOUT 1800)
        pony_lldb_exit_status("${_out}${_errout}" _rc)
    else()
        execute_process(
            COMMAND ${_run}
            WORKING_DIRECTORY "${WORKDIR}"
            RESULT_VARIABLE _rc
            TIMEOUT 1800)
    endif()
    set(${rc_var} "${_rc}" PARENT_SCOPE)
endfunction()

# Set out_var to the paths, relative to the packages directory, of the packages
# whose tests test_file registers: each `alias.Main.make().tests(test)` line in
# it, resolved through its `use alias = "path"` line. Any other line that calls
# `.tests(` is an error, so a registration in another form cannot be skipped.
function(_registered_packages test_file out_var)
    file(STRINGS "${test_file}" _lines)
    set(_aliases "")
    foreach(_line IN LISTS _lines)
        if(_line MATCHES "^use[ \t]+([A-Za-z_][A-Za-z0-9_]*)[ \t]*=[ \t]*\"([^\"]+)\"")
            set(_path_${CMAKE_MATCH_1} "${CMAKE_MATCH_2}")
        elseif(_line MATCHES "^[ \t]+([A-Za-z_][A-Za-z0-9_]*)\\.Main\\.make\\(\\)\\.tests\\(test\\)")
            list(APPEND _aliases "${CMAKE_MATCH_1}")
        elseif(_line MATCHES "\\.tests\\(" AND NOT _line MATCHES "^[ \t]*//")
            message(FATAL_ERROR
                "${test_file}: unrecognized test registration '${_line}'; write it as `alias.Main.make().tests(test)` on its own line")
        endif()
    endforeach()
    if(NOT _aliases)
        message(FATAL_ERROR "${test_file} registers no package tests")
    endif()
    set(_paths "")
    foreach(_alias IN LISTS _aliases)
        if(NOT DEFINED _path_${_alias})
            message(FATAL_ERROR
                "${test_file} registers tests from '${_alias}', which has no `use ${_alias} = \"...\"` line")
        endif()
        list(APPEND _paths "${_path_${_alias}}")
    endforeach()
    set(${out_var} "${_paths}" PARENT_SCOPE)
endfunction()

if(NOT PER_PACKAGE)
    message(STATUS "Compiling stdlib (${BUILD_NAME}) ...")
    _compile("${STDLIB_SRC}" _rc)
    if(NOT _rc EQUAL 0)
        message(FATAL_ERROR "compiling stdlib (${BUILD_NAME}) failed (exit ${_rc})")
    endif()
    message(STATUS "Compilation succeeded, running tests ...")
    _run_tests(_rc)
    if(NOT _rc EQUAL 0)
        message(FATAL_ERROR "stdlib tests (${BUILD_NAME}) failed (exit ${_rc})")
    endif()
    return()
endif()

_registered_packages("${STDLIB_SRC}/_test.pony" _packages)
get_filename_component(_packages_dir "${STDLIB_SRC}" DIRECTORY)
set(_failures "")
foreach(_pkg IN LISTS _packages)
    message(STATUS "Compiling ${_pkg} (${BUILD_NAME}) ...")
    _compile("${_packages_dir}/${_pkg}" _rc)
    if(NOT _rc EQUAL 0)
        message(STATUS "compiling ${_pkg} failed (exit ${_rc})")
        list(APPEND _failures "${_pkg} (compile, exit ${_rc})")
        continue()
    endif()
    # STDLIB_SRC/_test.pony's Main sets ponynoblock for the combined program.
    # Pass it so that each package runs with the same runtime options.
    _run_tests(_rc --ponynoblock)
    if(NOT _rc EQUAL 0)
        message(STATUS "${_pkg} tests failed (exit ${_rc})")
        list(APPEND _failures "${_pkg} (tests, exit ${_rc})")
    endif()
endforeach()
list(LENGTH _packages _count)
if(_failures)
    list(JOIN _failures "\n  " _report)
    message(FATAL_ERROR "stdlib per-package (${BUILD_NAME}): failures:\n  ${_report}")
endif()
message(STATUS "stdlib per-package (${BUILD_NAME}): all ${_count} packages passed")
