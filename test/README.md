# Tests

## Where to put a new test

Choose the lowest test layer that verifies the behavior:

1. **Compile errors and compile-only checks (no runtime assertion):** Put the test in `test/libponyc/`. `PassTest` supports multi-package tests (`add_module()`), diagnostic location and info-frame checks (`check_error_at()`, `check_nth_info()`), and compiling through `"reach"` or `"ir"`. Only add an `expected-compile-errors.txt` directory under `test/frontend-programs/` when the test must import real standard-library packages (such as `net`) or real `builtin` signatures that `default_builtin()` omits, and group same-pass errors into one file. Only add an `expected-compile-errors.txt` directory under `test/full-program-tests/` when the test depends on C code, `ifdef`, `Platform`, or a conditional `use`. For matrix variations in `test/libponyc/`, prefer parameterized `TEST_P` suites or table-driven loops inside one `TEST_F` over copying boilerplate tests.
2. **Runtime option parsing and runtime C internals:** Put the test in `test/libponyrt/` (`options/`, `gc/`, `asio/`, `sched/`). Only add or update an end-to-end test in `test/full-program-tests/` when changing the `pony_init` exit path or the `RuntimeOptions` struct ABI.
3. **LLVM IR, DWARF metadata, allocation counts, or cross-target ABI attributes:** Put the test in `test/libponyc/` (typically `codegen*.cc` — see `codegen_ffi.cc` for multi-triple checks, `codegen_match_narrow.cc` for allocation counts, `codegen_debug_info.cc` for DWARF checks, and `inherited_literal.cc` for anonymous-class counts).
4. **Runnable compiler or language tests without special process, linker, or reachability isolation:** Add a case to an existing program for the same area under `test/frontend-programs/` (target-independent), `test/inherit-programs/` (inherited methods), or `test/full-program-tests/` (codegen, GC, FFI, or ABI) instead of creating a new directory per case. Give each case distinct nominal traits or classes so reachability does not cross between cases. Follow `test/full-program-tests/call-union-any-method-of-intersection`, `test/frontend-programs/capability-set-iftype-conditions`, or `test/full-program-tests/codegen-trace-gc-object-beside-bare-lambda-in-union-stored-in-place`.
5. **Process, OS, linker, or whole-program reachability isolation:** Create a standalone directory under `test/full-program-tests/` only when the test requires `stdin`, OS signals, `SIGABRT`, custom `program-args.txt`, C linker symbol traps, or whole-program reachability isolation (such as `takes_fallback` or tracing walks over `Any` subtypes). When testing more than one abort, exit-code, or flag case, use one self-spawning program modeled on `test/full-program-tests/array-length-too-large`.

## frontend-programs

Pony programs whose result doesn't change with the target. See its README for
which programs belong there.

## full-program-runner

The tool that compiles and runs the programs in `frontend-programs`,
`full-program-tests` and `inherit-programs`.

## full-program-runner-fixtures

A stand-in compiler for the runner's own tests.

## full-program-tests

Pony programs whose result can change with the target: FFI, the runtime, code
generation, word size.

## inherit-programs

Pony programs about methods a type inherits from a trait or interface.

## libponyc

C++ unit tests for the compiler.

## libponyrt

C++ unit tests for the runtime.

## midbehavior-gc

A program that checks garbage collection inside a running behavior.

## mutation-*

Programs for the mutation-testing tests (`ponyc --mutate` and `pony-mutate`).

## noalloc-link

Programs for the link-time `\noalloc\` check.

## ponyc-driver

A stub compiler and ponylink, and a launcher, for the tests of the `ponyc`
driver.

## rt-stress

Runtime stress tests that ctest doesn't run.

## rt-systematic

Programs for the runtime's systematic-testing build.

## tracing-tests

Programs whose runtime tracing output the `tracing-tests` test checks.
