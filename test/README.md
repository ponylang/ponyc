# Tests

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
