## Fix `is` and `isnt` on tuples with a bare lambda element

`is` and `isnt` crashed the program or gave the wrong result when an operand was a tuple with a bare lambda element, the type of that operand was a union, and the other operand had a tuple or a `Pointer[None]` in the place of the bare lambda:

```pony
let f: @{(): I32} = @{(): I32 => 1}
let boxed: ((@{(): I32}, U8) | None) = (f, 1)
let nested: ((U8, U8), U8) = ((1, 2), 1)
nested is boxed
```

This comparison crashed the program. It now gives `false`.

When the type of the tuple with the bare lambda element was a union, `is` gave `true` for a bare lambda element and a `Pointer[None]` element that held the same address. It now gives `false`, as it does for a bare lambda value and a `Pointer[None]` outside a tuple.
