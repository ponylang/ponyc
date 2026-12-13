## Fix `is` for values of equal types written differently

`is` returned `false` when one side's type was an intersection with a concrete type and the other side's type was that concrete type, even when both held the same object:

```pony
let s: String = "a"
let t: (String & Stringable) = s
env.out.print((t is s).string()) // printed false
```

It also returned `false` for an object of a generic class, actor, or struct seen through two types that differ only in how their type arguments are written, such as `G[(String val | None)]` and `G[(None | String val)]`. In both cases, `is` now returns `true` when the two sides hold the same object.
