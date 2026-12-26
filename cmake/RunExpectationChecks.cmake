# ctest wrapper: check how the full-program runner compares a test's
# expected-stdout.txt and expected-compile-errors.txt, how it waits for the line
# in stdin-after-stdout.txt, and how --only and --shard select tests. Each case is one run of the runner over generated test
# directories; the case passes when the runner's exit status is the one expected
# and, for a run that must fail, its output names the reason. Give each
# comparison a case where it must fail.
#
# Fixtures are generated here rather than checked in, so programs whose
# expectations are wrong on purpose never sit in a tree a real suite scans.
#
# Args (passed with -D): RUNNER (the runner binary), COMPILER (ponyc),
# FAKE_COMPILER (test/full-program-runner-fixtures/fake-compiler.c, built),
# TEST_LIB, WORKDIR (a scratch dir the fixtures are generated under).

set(_fixture "${WORKDIR}/full-program-runner-expectations")
file(REMOVE_RECURSE "${_fixture}")
file(MAKE_DIRECTORY "${_fixture}/out")

set(_failures "")

# Write a file with exactly the given content (no line-end translation).
function(_put path content)
    file(WRITE "${path}" "${content}")
endfunction()

# Run the runner over TESTS_DIR with the given compiler and extra arguments.
# EXPECT is PASS or FAIL. PHRASE must appear in the runner's output; it can be
# empty for PASS.
function(_check name tests_dir compiler expect phrase)
    set(_args ${ARGN})
    execute_process(
        COMMAND "${RUNNER}" --max_parallel=1 --timeout_s=300
            "--compiler=${compiler}" "--output=${_fixture}/out"
            "--test_lib=${TEST_LIB}" ${_args} "${tests_dir}"
        WORKING_DIRECTORY "${_fixture}"
        RESULT_VARIABLE _rc
        OUTPUT_VARIABLE _out
        ERROR_VARIABLE _err)
    set(_output "${_out}${_err}")
    if(expect STREQUAL "PASS")
        if(NOT _rc EQUAL 0)
            set(_failures "${_failures}\n${name}: expected the run to pass; exit ${_rc}\n${_output}" PARENT_SCOPE)
        elseif(NOT phrase STREQUAL "" AND NOT _output MATCHES "${phrase}")
            set(_failures "${_failures}\n${name}: the run passed without '${phrase}'\n${_output}" PARENT_SCOPE)
        endif()
    else()
        if(_rc EQUAL 0)
            set(_failures "${_failures}\n${name}: expected the run to fail; it passed\n${_output}" PARENT_SCOPE)
        elseif(NOT _output MATCHES "${phrase}")
            set(_failures "${_failures}\n${name}: the run failed without '${phrase}'\n${_output}" PARENT_SCOPE)
        endif()
    endif()
endfunction()

set(_t "${_fixture}/tests")


set(_print_two "actor Main\n  new create(env: Env) =>\n    env.out.print(\"hello\")\n    env.out.print(\"world\")\n")
_put("${_t}/stdout-right/main.pony" "${_print_two}")
_put("${_t}/stdout-right/expected-stdout.txt" "hello\nworld\n")
_put("${_t}/stdout-wrong/main.pony" "${_print_two}")
_put("${_t}/stdout-wrong/expected-stdout.txt" "hello\n")
_put("${_t}/stdout-crlf-file/main.pony" "${_print_two}")
_put("${_t}/stdout-crlf-file/expected-stdout.txt" "hello\r\nworld\r\n")
_put("${_t}/stdout-crlf-program/main.pony"
    "actor Main\n  new create(env: Env) =>\n    env.out.write(\"hello\\r\\nworld\\r\\n\")\n")
_put("${_t}/stdout-crlf-program/expected-stdout.txt" "hello\nworld\n")

function(_stdin_after name code)
    _put("${_t}/${name}/main.pony"
        "actor Main\n  new create(env: Env) =>\n    ${code}\n")
    _put("${_t}/${name}/stdin-after-stdout.txt" "ready\n")
endfunction()

_stdin_after(stdin-after-never "env.out.print(\"other\")")
_stdin_after(stdin-after-part-of-a-line
    "env.out.print(\"already\\nready now\")")
_stdin_after(stdin-after-crlf "env.out.write(\"first\\r\\nready\\r\\n\")")
# This program ends only when its stdin ends.
_stdin_after(stdin-after-waits
    "env.input(object iso is InputNotify end)\n    env.out.>print(\"ready\").flush()")

set(_undefined "actor Main\n  new create(env: Env) =>\n    foo()\n")
set(_undefined_error "main.pony:3:5: can't find declaration of 'foo'")
_put("${_t}/errors-right/main.pony" "${_undefined}")
_put("${_t}/errors-right/expected-compile-errors.txt" "${_undefined_error}\n")
_put("${_t}/errors-crlf-file/main.pony" "${_undefined}")
_put("${_t}/errors-crlf-file/expected-compile-errors.txt" "${_undefined_error}\r\n")
_put("${_t}/errors-wrong-headline/main.pony" "${_undefined}")
_put("${_t}/errors-wrong-headline/expected-compile-errors.txt"
    "main.pony:3:5: can't find declaration of 'bar'\n")
_put("${_t}/errors-wrong-count/main.pony" "${_undefined}")
_put("${_t}/errors-wrong-count/expected-compile-errors.txt"
    "${_undefined_error}\n${_undefined_error}\n")
_put("${_t}/errors-but-compiles/main.pony" "${_print_two}")
_put("${_t}/errors-but-compiles/expected-compile-errors.txt" "${_undefined_error}\n")

# An error in a subpackage is matched by its path relative to the test
# directory.
set(_lib_main "use lib = \"lib\"\nactor Main\n  new create(env: Env) =>\n    lib.Lib()\n")
set(_lib_lib "primitive Lib\n  fun apply() =>\n    foo()\n")
set(_lib_error "lib/lib.pony:3:5: can't find declaration of 'foo'\n")
_put("${_t}/errors-subpackage/main.pony" "${_lib_main}")
_put("${_t}/errors-subpackage/lib/lib.pony" "${_lib_lib}")
_put("${_t}/errors-subpackage/expected-compile-errors.txt" "${_lib_error}")

# The real compiler's note on an error found in a provided method because of
# the type that provides it: a test must list it, which holds only while the
# runner recognises the compiler's words for it (see src/libponyc/ast/error.h).
set(_provided_main "trait T\n  fun ref _init() => None\nprimitive P is T\nactor Main\n  new create(env: Env) => None\n")
set(_provided_headline "main.pony:2:7: a primitive _init method must use box as the receiver capability\n")
_put("${_t}/note-real-provided-listed/main.pony" "${_provided_main}")
_put("${_t}/note-real-provided-listed/expected-compile-errors.txt"
    "${_provided_headline}    main.pony:3:16: in method '_init' inherited by P from T\n")
_put("${_t}/note-real-provided-unlisted/main.pony" "${_provided_main}")
_put("${_t}/note-real-provided-unlisted/expected-compile-errors.txt"
    "${_provided_headline}")

# The same program reached through a symlinked test directory: ponyc prints
# the real path, so the runner has to strip the canonical test directory.
# Windows is skipped: creating a symlink there can need privileges.
if(NOT CMAKE_HOST_WIN32)
    set(_real "${_fixture}/real/errors-subpackage")
    _put("${_real}/main.pony" "${_lib_main}")
    _put("${_real}/lib/lib.pony" "${_lib_lib}")
    _put("${_real}/expected-compile-errors.txt" "${_lib_error}")
    file(CREATE_LINK "${_real}" "${_t}/errors-symlinked" SYMBOLIC)
endif()

# Error output from the stand-in compiler, which prints fake-stderr.txt.

set(_err_head "Error:\nmain.pony:2:3: couldn't find 'f'\n    x.f()\n    ^\n")
set(_provided_note "main.pony:9:1: in method 'g' inherited by Bar from Foo")
set(_builtin_info "/somewhere/builtin/string.pony:10:3: definition is here")
set(_other_info "main.pony:7:3: method is here")

function(_info_block out)
    set(_block "    Info:\n")
    foreach(_line ${ARGN})
        string(APPEND _block "    ${_line}\n        source\n        ^\n")
    endforeach()
    set(${out} "${_block}" PARENT_SCOPE)
endfunction()

function(_fake name stderr expected)
    _put("${_t}/${name}/main.pony" "actor Main\n  new create(env: Env) => None\n")
    _put("${_t}/${name}/fake-stderr.txt" "${stderr}")
    _put("${_t}/${name}/expected-compile-errors.txt" "${expected}")
endfunction()

_info_block(_b "${_provided_note}")
_fake(note-provided-unlisted "${_err_head}${_b}" "main.pony:2:3: couldn't find 'f'\n")
_fake(note-provided-listed "${_err_head}${_b}"
    "main.pony:2:3: couldn't find 'f'\n    ${_provided_note}\n")
_info_block(_b "${_builtin_info}" "${_other_info}")
_fake(info-extra-unlisted "${_err_head}${_b}" "main.pony:2:3: couldn't find 'f'\n")
_fake(info-subsequence "${_err_head}${_b}"
    "main.pony:2:3: couldn't find 'f'\n    ${_other_info}\n")
_fake(info-missing "${_err_head}${_b}"
    "main.pony:2:3: couldn't find 'f'\n    main.pony:8:3: method is here\n")
_info_block(_b "${_other_info}" "${_provided_note}")
_fake(info-out-of-order "${_err_head}${_b}"
    "main.pony:2:3: couldn't find 'f'\n    ${_provided_note}\n    ${_other_info}\n")
_info_block(_b "${_provided_note}")
string(REPLACE "\n" "\r\n" _crlf "${_err_head}${_b}")
_fake(output-crlf "${_crlf}"
    "main.pony:2:3: couldn't find 'f'\n    ${_provided_note}\n")

# No fake-stderr.txt: the stand-in compiler crashes.
_put("${_t}/compiler-crash/main.pony" "actor Main\n  new create(env: Env) => None\n")
_put("${_t}/compiler-crash/expected-compile-errors.txt" "${_undefined_error}\n")


_check(stdout-right "${_t}" "${COMPILER}" PASS "" --only=stdout-right)
_check(stdout-wrong "${_t}" "${COMPILER}" FAIL "stdout differs" --only=stdout-wrong)
_check(stdout-crlf-file "${_t}" "${COMPILER}" PASS "" --only=stdout-crlf-file)
_check(stdout-crlf-program "${_t}" "${COMPILER}" PASS "" --only=stdout-crlf-program)
_check(stdin-after-never "${_t}" "${COMPILER}" FAIL "exited without printing the line"
    --only=stdin-after-never)
_check(stdin-after-part-of-a-line "${_t}" "${COMPILER}" FAIL
    "exited without printing the line" --only=stdin-after-part-of-a-line)
_check(stdin-after-crlf "${_t}" "${COMPILER}" PASS "" --only=stdin-after-crlf)
_check(stdin-after-waits "${_t}" "${COMPILER}" PASS "" --only=stdin-after-waits)
_check(errors-right "${_t}" "${COMPILER}" PASS "" --only=errors-right)
_check(errors-crlf-file "${_t}" "${COMPILER}" PASS "" --only=errors-crlf-file)
_check(errors-wrong-headline "${_t}" "${COMPILER}" FAIL "headline differs"
    --only=errors-wrong-headline)
_check(errors-wrong-count "${_t}" "${COMPILER}" FAIL "expected 2 error"
    --only=errors-wrong-count)
_check(errors-but-compiles "${_t}" "${COMPILER}" FAIL "the program compiled"
    --only=errors-but-compiles)
_check(errors-subpackage "${_t}" "${COMPILER}" PASS "" --only=errors-subpackage)
_check(note-real-provided-listed "${_t}" "${COMPILER}" PASS ""
    --only=note-real-provided-listed)
_check(note-real-provided-unlisted "${_t}" "${COMPILER}" FAIL "unlisted note"
    --only=note-real-provided-unlisted)
if(NOT CMAKE_HOST_WIN32)
    _check(errors-symlinked "${_t}" "${COMPILER}" PASS "" --only=errors-symlinked)
endif()

_check(note-provided-unlisted "${_t}" "${FAKE_COMPILER}" FAIL "unlisted note"
    --only=note-provided-unlisted)
_check(note-provided-listed "${_t}" "${FAKE_COMPILER}" PASS "" --only=note-provided-listed)
_check(info-extra-unlisted "${_t}" "${FAKE_COMPILER}" PASS "" --only=info-extra-unlisted)
_check(info-subsequence "${_t}" "${FAKE_COMPILER}" PASS "" --only=info-subsequence)
_check(info-missing "${_t}" "${FAKE_COMPILER}" FAIL "Info line missing"
    --only=info-missing)
_check(info-out-of-order "${_t}" "${FAKE_COMPILER}" FAIL "Info line missing or out of order"
    --only=info-out-of-order)
_check(output-crlf "${_t}" "${FAKE_COMPILER}" PASS "" --only=output-crlf)
_check(compiler-crash "${_t}" "${FAKE_COMPILER}" FAIL "compiler crashed"
    --only=compiler-crash)
_check(only-unmatched "${_t}" "${COMPILER}" FAIL "--only names no test"
    --only=no-such-test)

# `b` and `d` fail and `a` and `c` pass, so a run of two tests that all pass is
# `a` and `c`, and one with two failures is `b` and `d`. The directories are
# created out of order because some filesystems list them in that order.
set(_s "${_fixture}/shards")
foreach(_test b d a c)
    _put("${_s}/${_test}/main.pony" "${_print_two}")
endforeach()
foreach(_test a c)
    _put("${_s}/${_test}/expected-stdout.txt" "hello\nworld\n")
endforeach()
foreach(_test b d)
    _put("${_s}/${_test}/expected-stdout.txt" "hello\n")
endforeach()
_check(shard-first-of-two "${_s}" "${COMPILER}" PASS "Running 2 tests" --shard=1/2)
_check(shard-second-of-two "${_s}" "${COMPILER}" FAIL "2 test.s., listed below"
    --shard=2/2)
_check(shard-malformed "${_s}" "${COMPILER}" FAIL "must be I/N" --shard=2)
_check(shard-zero "${_s}" "${COMPILER}" FAIL "doesn't exist" --shard=0/2)
_check(shard-too-high "${_s}" "${COMPILER}" FAIL "doesn't exist" --shard=3/2)
_check(shard-empty "${_s}" "${COMPILER}" FAIL "without tests" --shard=5/5)
_check(shard-with-only "${_s}" "${COMPILER}" FAIL "can't be used together"
    --shard=1/2 --only=a)

# Directories that are not valid tests fail the whole run at discovery.

_put("${_fixture}/broken-both/t/main.pony" "${_print_two}")
_put("${_fixture}/broken-both/t/expected-stdout.txt" "hello\nworld\n")
_put("${_fixture}/broken-both/t/expected-compile-errors.txt" "${_undefined_error}\n")
_check(broken-stdout-and-errors "${_fixture}/broken-both" "${COMPILER}" FAIL
    "could not be configured")
_put("${_fixture}/broken-stdin-after/t/main.pony" "${_print_two}")
_put("${_fixture}/broken-stdin-after/t/stdin-after-stdout.txt" "\n")
_check(broken-stdin-after-blank "${_fixture}/broken-stdin-after" "${COMPILER}"
    FAIL "unable to read a line from")
_put("${_fixture}/broken-stdin-after-two/t/main.pony" "${_print_two}")
_put("${_fixture}/broken-stdin-after-two/t/stdin-after-stdout.txt" "hello\nworld\n")
_check(broken-stdin-after-two-lines "${_fixture}/broken-stdin-after-two"
    "${COMPILER}" FAIL "unable to read a line from")
_put("${_fixture}/broken-exit/t/main.pony" "${_undefined}")
_put("${_fixture}/broken-exit/t/expected-exit-code.txt" "0\n")
_put("${_fixture}/broken-exit/t/expected-compile-errors.txt" "${_undefined_error}\n")
_check(broken-exit-and-errors "${_fixture}/broken-exit" "${COMPILER}" FAIL
    "could not be configured")
_put("${_fixture}/broken-info-first/t/main.pony" "${_undefined}")
_put("${_fixture}/broken-info-first/t/expected-compile-errors.txt"
    "    main.pony:1:1: an Info line with no headline\n${_undefined_error}\n")
_check(broken-info-before-headline "${_fixture}/broken-info-first" "${COMPILER}"
    FAIL "an Info line comes before any headline")
_put("${_fixture}/broken-no-errors/t/main.pony" "${_undefined}")
_put("${_fixture}/broken-no-errors/t/expected-compile-errors.txt" "\n")
_check(broken-errors-file-lists-none "${_fixture}/broken-no-errors"
    "${COMPILER}" FAIL "lists no errors")

if(NOT _failures STREQUAL "")
    message(FATAL_ERROR "full-program runner expectation checks failed:${_failures}")
endif()
