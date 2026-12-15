## Allow `digestof` on any expression

`digestof` accepted only a field, a local, a parameter, a tuple element or `this`. Any other operand was an error, "can only get the digest of a field, local, parameter or this", and the way around it was to bind the value to a local first. `digestof` now takes any expression that has a value:

```pony
class Cell
  new ref create() => None
  fun get(): Cell box => this

actor Main
  new create(env: Env) =>
    let c = Cell
    let d1 = digestof c.get()
    let d2 = digestof (U64(1), U64(2))
```

The operand parses like the operand of `not`. An operand that starts with `try`, `match`, `recover`, `consume`, `repeat`, `with`, `ifdef` or `iftype` needs parentheses: `digestof (try f()? else x end)`.

A literal in the operand needs a type, because `digestof` doesn't give it one. `digestof 1` is an error, and `digestof U64(1)` isn't.
