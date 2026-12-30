## Fix `this->` in primitive `fun box` methods checking `this` as `ref`

In a `fun box` method declared directly on a `primitive`, `this` can only be `val` or `box`, never `ref`. Previously, `ponyc` still checked `this` as `ref` when comparing lambda types and structural subtypes containing `this->`, rejecting valid programs such as:

```pony
primitive P
  fun f(): USize =>
    let g: {(): this->String ref} = {(): String val => "hello"}
    let g2: {(this->String ref): None} = {(x) => None}
    let h: {(String val): None} = g2
    h("a")
    g().size()
```

`ponyc` now restricts `this->` in a `primitive`'s own `fun box` methods and lambda types to `{val, box}`, while keeping `{ref, val, box}` for `trait`-inherited methods, stateful object-literal methods, declaration-level `iftype` guards, intersection types, and supertype or interface comparisons.
