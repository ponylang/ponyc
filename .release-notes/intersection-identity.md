## Fix `is` for the same object seen through different types

`is` returned `false` when one side's type was an intersection with a concrete type and the other side's type was that concrete type, even when both held the same object:

```pony
let s: String = "a"
let t: (String & Stringable) = s
env.out.print((t is s).string()) // printed false
```

It also returned `false` for an object of a generic class, actor, or struct seen through two types that differ only in how their type arguments are written, such as `G[(String val | None)]` and `G[(None | String val)]`, and for an object seen through a concrete type and an abstract type with a capability the concrete type can't be a subtype of, such as `C box` and `Any ref`. In all of these cases, `is` now returns `true` when the two sides hold the same object.
