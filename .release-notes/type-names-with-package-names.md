## Fix different types getting mixed up because of package names

`ponyc` gives each type an internal name made from the name of its package and the name of the type. Two different types could get the same internal name, and then the program used one of them for both.

It could happen with a private type in one package and a type in a package with a similar name. `_C` in a package called `foo` and `C` in a package called `foo_` got the same name, so a call to one of them ran code of the other. It could also happen when a union, an intersection or a tuple was a type argument and a package had a name such as `u2`, `i2` or `t2`. A `match` could then take the wrong branch.

A private type in your program could have the same internal name as a private type in the standard library's `builtin` package. This valid program didn't compile:

```pony
primitive _ToString
  fun hello(): String => "hello"

actor Main
  new create(env: Env) =>
    env.out.print(_ToString.hello())
    env.out.print(U32(42).string())
```

All of these now work.

The internal names of types from packages look different because of this. A `$` now follows the name of the package, and it replaces each underscore in that name, so `collections_List` is now `collections$List` and `pony_test_PonyTest` is `pony$test$PonyTest`. A private type of `builtin` has `builtin$` in front. You can see these names in a debugger, in a runtime trace and in some error messages. If you use one in a sanitizer suppressions file, write `*` for each `$`, because a `$` ends a pattern there. Types of your own program and public types of `builtin` have the same names as before.
