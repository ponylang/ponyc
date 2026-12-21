## Fix `.>` letting you change a `val` after a `fun trn` call on an `iso`

A `fun trn` method can consume `this` and store it as a `val`. After you called such a method with `.>` on an `iso` that nothing else refers to, the compiler still let you call `ref` methods on the object. That could change an object that other code holds as a `val`:

```pony
class Counter
  var count: U64 = 0
  fun trn freeze(out: Array[Counter val] ref) => out.push(consume this)
  fun ref increment() => count = count + 1

actor Main
  new create(env: Env) =>
    let frozen = Array[Counter val]
    (recover iso Counter end)
      .>freeze(frozen)
      .>increment()
```

The compiler now rejects the call to `increment`. After a `fun trn` method, the chain gives a `box`, as it already did for a `trn`. You can still call `box` methods on it. If you need to change the object, do that before the `fun trn` call:

```pony
    (recover iso Counter end)
      .>increment()
      .>freeze(frozen)
```

In generic code, a chain through a `fun trn` method on an `A: Counter trn` now gives an `A box`, and a chain through a `fun iso` method on an `A: Counter iso` gives an `A tag`. A lambda can now capture the result of such a chain.

Some code that keeps the result of such a chain from an `iftype` in a variable no longer compiles. In this example, `touch` is a `fun trn` method. After the `iftype`, `B` could be a `ref`, and a `box` isn't a `ref`:

```pony
  fun f[A: Counter trn, B: Counter #any](x: A): (B! | None) =>
    let y = iftype A <: B then (consume x).>touch() else None end
    y
```

Return the `iftype` directly, or use `Counter box` in place of `B!`:

```pony
  fun f[A: Counter trn, B: Counter #any](x: A): (B! | None) =>
    iftype A <: B then (consume x).>touch() else None end
```
