## Fix `pony-agent-server` crash when inspecting an expression without a value

The `inspect` query of `pony-agent-server` stopped the server at some expressions that have no value, such as the `=` in `_ = foo()`:

```
src/libponyc/type/alias.c:871: sendable: Assertion `0` failed.
```

A `compile_intrinsic` in `builtin` did the same. The answer now has `"sendable": false` for these expressions, and the server goes on.

`CompileSession.is_sendable` in `pony_compiler` had the same problem. It returns `false` for the type of such an expression now.
