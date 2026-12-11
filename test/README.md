# Tests

What each directory here holds:

- `frontend-programs/`: Pony programs whose result doesn't change with the
  target. See its README for which programs belong there.
- `full-program-runner/`: the tool that compiles and runs the programs in
  `frontend-programs/`, `full-program-tests/` and `inherit-programs/`.
- `full-program-runner-fixtures/`: a stand-in compiler for the runner's own
  tests.
- `full-program-tests/`: Pony programs whose result can change with the
  target: FFI, the runtime, code generation, word size.
- `inherit-programs/`: Pony programs about methods a type inherits from a trait
  or interface.
- `libponyc/`: C++ unit tests for the compiler.
- `libponyrt/`: C++ unit tests for the runtime.
- `midbehavior-gc/`: a program that checks garbage collection inside a running
  behavior.
- `mutation-*/`: programs for the mutation-testing tests (`ponyc --mutate` and
  `pony-mutate`).
- `noalloc-link/`: programs for the link-time `\noalloc\` check.
- `ponyc-driver/`: a stub compiler and ponylink, and a launcher, for the tests
  of the `ponyc` driver.
- `rt-stress/`: runtime stress tests that ctest doesn't run.
- `rt-systematic/`: programs for the runtime's systematic-testing build.
- `tracing-tests/`: programs whose runtime tracing output the `tracing-tests`
  test checks.
