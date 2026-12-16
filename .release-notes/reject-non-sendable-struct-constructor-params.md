## Reject non-sendable parameters in iso, trn, and val struct constructors

Every parameter of a `new iso`, `new trn`, or `new val` constructor on a `struct` must be sendable (`iso`, `val`, `tag`, `#send`, or `#share`), as on a `class`. Before, `ponyc` accepted non-sendable parameters on those `struct` constructors. Code could store a `ref` value in a field of a `val` struct, read that field back as `val`, and mutate the value through the original `ref` alias:

```pony
struct S
  let arr: Array[U8] ref
  new val create(a: Array[U8] ref) => arr = a

actor Main
  new create(env: Env) =>
    let a: Array[U8] ref = [1]
    let s: S val = S.create(a)
    let v: Array[U8] val = s.arr
    a.push(2)
```

`ponyc` now rejects non-sendable parameters on `iso`, `trn`, and `val` `struct` constructors with `this parameter must be sendable (iso, val or tag)`.

To update affected code, make the parameter sendable (`iso`, `val`, `tag`, `#send`, or `#share`):

```pony
struct S
  let arr: Array[U8] val
  new val create(a: Array[U8] val) => arr = a
```

Or use a `ref`, `box`, or `tag` constructor (`ref` is the default when no capability is written):

```pony
struct S
  let arr: Array[U8] ref
  new create(a: Array[U8] ref) => arr = a
```
