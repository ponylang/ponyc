# Inherited-method programs

Each directory here is a Pony program about methods a type inherits from a
trait or interface: default method bodies, the object literals and lambdas
written in them, their default arguments, and the errors ponyc reports for
them. Each program either compiles and prints what its `expected-stdout.txt`
holds, or fails to compile with the errors in its `expected-compile-errors.txt`.
Each program's main file (usually `main.pony`) starts with a comment saying
what the program checks and what it expects.

The suite runs with the full-program runner, the same way as
`test/full-program-tests`, and every program is compiled with `--checktree`:

```bash
ctest --preset debug -R inherit-programs
```

## Adding new tests

See [Where to put a new test](../README.md#where-to-put-a-new-test) before
adding a directory here. Put new compile-error and compile-only inheritance
tests in `test/libponyc/` (such as `provided_method.cc`, `inherited_literal.cc`,
`default_args.cc`, or `default_literal.cc`), and add new runnable cases to an
existing program instead of creating one directory per case.

## Expected files

Each program has an `expected-stdout.txt` or an `expected-compile-errors.txt`,
as described in `test/full-program-tests/README.md`.

## Groups

The runner treats each directory as one test and doesn't look below it, so
groups are a prefix on the directory name. A new program goes in the group of
the behavior its comment describes. Some programs declare no trait or
interface: they check the same compiler code with plain types, methods and
literals.

- `name-binding-`: names in an inherited method body mean what they mean where
  the body is written: types, values, packages, `use` aliases, methods of other
  types (#6710, #6711, #6725, #6729).
- `signature-`: combining inherited signatures and bodies: comparing two
  declarations of one method, guards and specializations, bodies from another
  trait, ambiguous bodies, which provider supplies a body (#6722, #6728, #6733).
- `privacy-`: private types and methods in inherited code, which is checked in
  the package where it is written, including private types that arrive
  through type arguments, and private types a public alias makes accessible.
- `narrowing-`: `iftype` and guard narrowing in inherited code, which is typed
  once, where it is written, as a generic class's code is: branches that can't
  run for an inheriting type, members found only through a narrowing, and
  specializations that can't run (#6735).
- `diagnostics-`: what errors in inherited code report. An error in a trait's
  code is reported once, where it is written (#6724). An error found in a
  provided method because of the type that provides it carries a note naming
  the method, the providing type and the trait it came from.
- `object-literal-`: object literals and lambdas written in ordinary code: the
  default methods they inherit (#6731), what they capture, and their fields
  and result types.
- `trait-literal-`: object literals and lambdas written in a trait's methods:
  the one class each makes, which every inheriting type uses, what it captures
  and how that is typed, literals whose types grow, literals that refer to
  their own trait, and declaration order.
- `literal-identity-`: when two literals are the same type: `is`, `digestof`,
  shared classes, and the type parameters a literal takes (#6736).
- `default-argument-`: default arguments of inherited methods: where they are
  checked (once, in the trait that declares them), which method's default a
  call runs, and defaults that depend on themselves.
- `source-location-`: `__loc` in inherited code and in anonymous classes.
- `mutation-`: inherited methods whose signatures carry mutation-testing
  annotations such as `\nomutate\`. The programs compile without `--mutate`,
  so they check that the annotations don't change which body or class a type
  gets; the `mutation-*` ctests compile with `--mutate`.
- `debug-info-`: code written in another file than the type that runs it:
  inherited method bodies and default arguments; the programs compile and
  print.
- `codegen-`: the code generated for inherited method bodies: a `match` on a
  call whose method returns a narrower machine word or tuple than the trait
  declares; the programs check that each match takes the case its patterns
  give.

## Lint

`.pony-lint.json` turns off the style and safety rules here, as in
`test/full-program-tests`: the programs are written to exercise the compiler,
not to follow the style guide.
