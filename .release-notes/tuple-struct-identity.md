## Fix `is` for tuples with different structs or pointers

If a tuple was in a union, `is` and `isnt` compared the structs and pointers in it only by address. Pointers of different types at the same address were the same value, although comparing the two pointers on their own gives `false`:

```pony
type T is ((Pointer[U8] tag, U8) | (Pointer[U16] tag, U8))

actor Main
  new create(env: Env) =>
    let a: T = (Pointer[U8], 1)
    let b: T = (Pointer[U16], 1)
    env.out.print((a is b).string())
```

This printed `true`, and prints `false` now. The same goes for a struct and another struct that's embedded at its start, and for a pointer and the object that it points to.

`is` could also give `false` for one struct compared with itself, if its type has a recursive type alias in its type arguments. It gives `true` now.
