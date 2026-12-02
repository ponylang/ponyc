## Reject don't-care local declarations in value position

Previously, `ponyc` accepted don't-care local declarations (`let _`, `let _: T`, `var _`, or `var _: T`) in value position during typechecking, and then either failed during code generation or silently evaluated an assignment to its right-hand side:

```pony
let y: (U32 | None) = (let _: (U32 | None) = U32(1))
let z: U32 = (let _: U32 = U32(1))
let p: (U32, U32) = ((let _: U32, x) = (U32(1), U32(2)))
let w: U32 = (var _: U32)
```

`ponyc` now rejects don't-care local declarations in value position at compile time with `can't read from '_'` (or `left side must be something that can be assigned to` inside a tuple assignment), matching `_ = ...`.
