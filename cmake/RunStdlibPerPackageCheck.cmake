# ctest wrapper: check RunStdlibTest.cmake's per-package mode against fixture
# packages. Each fixture has a stdlib/_test.pony that is only read, never
# compiled, so the fixture packages are plain programs without pony_test.
#
# Args (passed with -D): PONYC, WORKDIR (the build output directory; the
# fixtures go in a subdirectory of it).

set(_root "${WORKDIR}/stdlib-wrapper-runs-each-package")
set(_wrapper "${CMAKE_CURRENT_LIST_DIR}/RunStdlibTest.cmake")
file(REMOVE_RECURSE "${_root}")

# Clear the debugger and the excludes from the caller's environment. Either one
# changes the output this check reads.
unset(ENV{PONY_TEST_DEBUGGER})
unset(ENV{PONY_STDLIB_TEST_EXCLUDES})

set(_failed FALSE)

function(_write_program dir line)
    file(WRITE "${dir}/main.pony"
        "actor Main\n  new create(env: Env) =>\n    ${line}\n")
endfunction()

# Run RunStdlibTest.cmake in per-package mode on the fixture in case_dir.
# Set rc_var and output_var to its exit status and combined output.
function(_run_wrapper case_dir rc_var output_var)
    execute_process(
        COMMAND "${CMAKE_COMMAND}"
            "-DPONYC=${PONYC}"
            "-DSTDLIB_SRC=${case_dir}/stdlib"
            "-DWORKDIR=${case_dir}"
            "-DSOURCE_DIR=${case_dir}"
            "-DBUILD_NAME=per-package-check"
            -DPER_PACKAGE=ON
            -P "${_wrapper}"
        WORKING_DIRECTORY "${case_dir}"
        RESULT_VARIABLE _rc
        OUTPUT_VARIABLE _out
        ERROR_VARIABLE _err)
    set(${rc_var} "${_rc}" PARENT_SCOPE)
    set(${output_var} "${_out}${_err}" PARENT_SCOPE)
endfunction()

function(_expect name text output)
    string(FIND "${output}" "${text}" _pos)
    if(_pos EQUAL -1)
        message("FAIL ${name}: output lacks '${text}'\n${output}")
        set(_failed TRUE PARENT_SCOPE)
    else()
        message(STATUS "PASS ${name}")
    endif()
endfunction()

function(_expect_absent name text output)
    string(FIND "${output}" "${text}" _pos)
    if(_pos EQUAL -1)
        message(STATUS "PASS ${name}")
    else()
        message("FAIL ${name}: output contains '${text}'\n${output}")
        set(_failed TRUE PARENT_SCOPE)
    endif()
endfunction()

# Every registered package compiles and passes. One registration uses an alias
# that differs from the package's directory name, with a nested path and no
# space before `=`. An unaliased use, an alias that registers nothing, and a
# commented-out registration are ignored.
set(_case "${_root}/passing")
file(WRITE "${_case}/stdlib/_test.pony" [=[
use "pony_test"
use alpha = "alpha"
use beta_renamed= "nested/beta"
use unused = "unused"

actor Main is TestList
  new create(env: Env) => PonyTest(env, this)

  fun tag tests(test: PonyTest) =>
    // unused.Main.make().tests(test)
    alpha.Main.make().tests(test)
    beta_renamed.Main.make().tests(test)
]=])
_write_program("${_case}/alpha" "env.out.print(\"ran alpha\")")
_write_program("${_case}/nested/beta" "env.out.print(\"ran beta\")")
_run_wrapper("${_case}" _rc _output)
if(NOT _rc EQUAL 0)
    message("FAIL passing: wrapper exited ${_rc}\n${_output}")
    set(_failed TRUE)
endif()
_expect("passing: alpha ran" "ran alpha" "${_output}")
_expect("passing: nested beta ran" "ran beta" "${_output}")
_expect("passing: runs with --ponynoblock" "--ponynoblock" "${_output}")
_expect("passing: summary" "all 2 packages passed" "${_output}")

# A compile failure and a test failure fail the run. The packages after them
# still run, and the report names each failure. A package that fails to
# compile does not run the binary that the package before it left behind.
set(_case "${_root}/failing")
file(WRITE "${_case}/stdlib/_test.pony" [=[
use first = "first"
use broken = "broken"
use failing = "failing"
use alpha = "alpha"

actor Main
  fun tag tests(test: PonyTest) =>
    first.Main.make().tests(test)
    broken.Main.make().tests(test)
    failing.Main.make().tests(test)
    alpha.Main.make().tests(test)
]=])
_write_program("${_case}/first" "env.out.print(\"ran first\")")
_write_program("${_case}/broken" "this is not pony")
_write_program("${_case}/failing" "env.exitcode(1)")
_write_program("${_case}/alpha" "env.out.print(\"ran alpha\")")
_run_wrapper("${_case}" _rc _output)
if(_rc EQUAL 0)
    message("FAIL failing: wrapper succeeded\n${_output}")
    set(_failed TRUE)
endif()
_expect("failing: names the compile failure" "broken (compile" "${_output}")
_expect("failing: names the test failure" "failing (tests, exit 1)" "${_output}")
_expect("failing: runs packages after a failure" "ran alpha" "${_output}")
string(FIND "${_output}" "ran first" _first)
string(FIND "${_output}" "ran first" _last REVERSE)
if(NOT _first EQUAL _last)
    message("FAIL failing: a package that failed to compile ran the binary left by the package before it\n${_output}")
    set(_failed TRUE)
else()
    message(STATUS "PASS failing: no run for a package that failed to compile")
endif()

# A registration without a matching use line fails before compiling anything.
set(_case "${_root}/unknown-alias")
file(WRITE "${_case}/stdlib/_test.pony" [=[
use alpha = "alpha"

actor Main
  fun tag tests(test: PonyTest) =>
    alpha.Main.make().tests(test)
    missing.Main.make().tests(test)
]=])
_write_program("${_case}/alpha" "env.out.print(\"ran alpha\")")
_run_wrapper("${_case}" _rc _output)
if(_rc EQUAL 0)
    message("FAIL unknown-alias: wrapper succeeded\n${_output}")
    set(_failed TRUE)
endif()
_expect("unknown-alias: names the alias" "registers tests from 'missing'" "${_output}")
_expect_absent("unknown-alias: compiles nothing" "Compiling alpha" "${_output}")

# A registration in another form fails the run.
set(_case "${_root}/unrecognized")
file(WRITE "${_case}/stdlib/_test.pony" [=[
use alpha = "alpha"

actor Main
  fun tag tests(test: PonyTest) =>
    ifdef posix then alpha.Main.make().tests(test) end
]=])
_run_wrapper("${_case}" _rc _output)
if(_rc EQUAL 0)
    message("FAIL unrecognized: wrapper succeeded\n${_output}")
    set(_failed TRUE)
endif()
_expect("unrecognized: names the line" "unrecognized test registration" "${_output}")

# A test file that registers no packages fails the run.
set(_case "${_root}/empty")
file(WRITE "${_case}/stdlib/_test.pony" [=[
use alpha = "alpha"

actor Main
  fun tag tests(test: PonyTest) =>
    None
]=])
_run_wrapper("${_case}" _rc _output)
if(_rc EQUAL 0)
    message("FAIL empty: wrapper succeeded\n${_output}")
    set(_failed TRUE)
endif()
_expect("empty: reports no registrations" "registers no package tests" "${_output}")

if(_failed)
    message(FATAL_ERROR "stdlib per-package mode check failed")
endif()
