# Frontend programs

Each directory here is one Pony program whose result doesn't change with the
target: the compiler front end decides it, and nothing in it depends on the
word size, the operating system or the ABI. The full-program runner runs these
programs the same way as the ones in `test/full-program-tests`:

```bash
ctest --preset debug -R "^frontend-programs$"
```

The ctest test has the labels `ci-core` and `frontend`. `-LE frontend` leaves
it out.

## Which programs belong here

Judge a program by what it was written to test. Machine words, tuples or
printed numbers that the program uses only along the way don't matter.

A program belongs here when only the compiler front end decides its result:

- parsing and sugar
- name resolution, including `use` of other Pony packages
- type checking, capabilities and type inference
- `iftype` and method specialization selection, and method lookup
- trait and interface default methods
- reification of generic types and methods
- type aliases
- the compile errors these produce

A program goes in `test/full-program-tests` instead when its result can change
with the target:

- it calls C code, or an FFI function other than `@pony_exitcode`
- it uses `ifdef`, `Platform` or a `use` with an `if` condition
- it passes runtime options
- it depends on the word size or the memory layout: `USize` values near their
  limits, `Pointer`, `struct`, `embed` fields, identity with `is` on values,
  `digestof`
- it depends on the C library, for example through float formatting
- it tests the runtime: garbage collection, scheduling, message order,
  signals, stdin, timers
- it tests the code generated for values: boxing or matching machine words and
  tuples, numeric conversion, the optimizer, debug info
- it guards a fix in code generation, the runtime or the ABI. Where the fix is
  decides this, not where the bug showed: a fix in type checking for a program
  that used to crash code generation belongs here.

When in doubt, put the program in `test/full-program-tests`. That test has no
`frontend` label.

## What a test directory can hold

A program here can have an `expected-exit-code.txt`, an `expected-stdout.txt`
or an `expected-compile-errors.txt`, as described in
`test/full-program-tests/README.md`. A directory here must not hold other test
files:

- `c-src/` libraries are built only for `test/full-program-tests`.
- `.gitattributes` keeps the line endings of `stdin.txt` only in
  `test/full-program-tests`.
- A C shim, a `stdin.txt`, a `stdin-delay-seconds.txt` or a `program-args.txt`
  makes the program depend on the target, so it belongs in
  `test/full-program-tests`.

## Lint

`.pony-lint.json` turns off the style and safety rules here, as in
`test/full-program-tests`: the programs are written to exercise the compiler,
not to follow the style guide.
