## Fix `is` for the same object seen through different types

`is` returned `false` for the same object or value seen through two different types in these cases:

- an intersection with a concrete type and that concrete type, such as `(String & Stringable)` and `String`
- two spellings of the type arguments of a generic class, actor, or struct, such as `G[(String val | None)]` and `G[(None | String val)]`
- a concrete type and an abstract type with a different capability, such as `C box` and `Any ref`, or `U32 box` and `Any val`

```pony
let s: String = "a"
let t: (String & Stringable) = s
env.out.print((t is s).string()) // printed false
```

In each of these cases, `is` now returns `true` when the two sides hold the same object or value.
