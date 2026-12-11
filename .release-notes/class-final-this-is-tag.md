## Restrict what a class's `_final` can do with `this`

When the garbage collector runs a class instance's `_final`, the objects that instance's fields refer to may already have been freed, or another actor may still be using them. A `_final` that read such a field could read freed memory or race with that other actor. In a class's `_final`, `this` is now a `tag`, except when the code reads a field of `this` whose type is a primitive (such as `I32`, `Bool`, `None`, or your own `primitive`) or a `Pointer`. A class's `_final` can read such a field directly or through `embed` fields, as in `_inner.fd`, where `_inner` is an `embed` field. A `Pointer[A]` field reads as `Pointer[A] tag`, which you can still test with `is_null()` and pass to an FFI call that takes a `Pointer[A] tag` or a `Pointer[None]`.

The rule covers every class `_final` (named classes, object literals and lambdas named `_final`) and every trait's default `_final`, whichever type inherits it. A `_final` written in an actor or a primitive is unchanged.

Reading any other field is now a compile error in a class's `_final`. That includes a union of primitives such as `(I32 | None)`, a tuple, a field whose type is a type parameter, and a `NullablePointer`. Using an `embed` field as a value, and calling a method that needs more than a `tag` receiver, are also errors. Keep what the cleanup needs in primitive and `Pointer` fields, using a value such as `-1` in place of `None`, and do any other cleanup in a method your code calls, such as `dispose`. An `embed` field's own `_final` runs before the enclosing class's `_final`, so a `Pointer` you read through an `embed` field may already have been released by that field's `_final`.

Before:

```pony
use @ctx_free[None](ctx: Pointer[_Ctx] box)

primitive _Ctx

class Session
  let _ctx: Pointer[_Ctx]
  let _name: String

  new create(ctx: Pointer[_Ctx], name: String) =>
    _ctx = ctx
    _name = name

  fun _final() =>
    if _name.size() > 0 then @ctx_free(_ctx) end
```

After:

```pony
use @ctx_free[None](ctx: Pointer[_Ctx] tag)

primitive _Ctx

class Session
  let _ctx: Pointer[_Ctx]
  let _name: String

  new create(ctx: Pointer[_Ctx], name: String) =>
    _ctx = ctx
    _name = name

  fun _final() =>
    if not _ctx.is_null() then @ctx_free(_ctx) end
```

The FFI declaration now takes a `Pointer[_Ctx] tag` instead of a `Pointer[_Ctx] box`, because that is what `_final` reads from `_ctx`, and the `if` condition no longer reads `_name`.
