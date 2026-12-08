## Fix capturing a non-sendable variable from outside a `recover` block

Inside a `recover` block, a lambda that captured a non-sendable variable from outside the block by name, or used it implicitly, failed to compile, and so did an object literal that used it:

```pony
class C
  fun tag id(): U8 => 1

actor Main
  new create(env: Env) =>
    let x: C ref = C
    let f: {(): U8} val = recover val
      {()(x): U8 => x.id()} val
    end
```

This was rejected, with "this parameter must be sendable (iso, val or tag)" or "argument not assignable to parameter", while capturing `x = x` compiled. Inside a `recover`, a non-sendable variable from outside it is read as a `tag`, and these captures now get that `tag` type too. The lambda can call `tag` methods on it, as in the example.
