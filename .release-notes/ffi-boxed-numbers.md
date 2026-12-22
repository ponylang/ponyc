## Fix wrong values passed to C for numbers in unions and interfaces

An FFI call could pass the wrong value when the argument was a union of one number type and the parameter was that number. This should print `5`. On 64-bit platforms, it printed a different large number each time, because C got an address:

```pony
use @llabs[I64](x: I64 box)

actor Main
  new create(env: Env) =>
    let x: (I64 ref | I64 val) = I64(-5)
    env.out.print(@llabs(x).string())
```

It could also pass the wrong value when the argument was a number and the parameter was a union, an interface or a trait, such as `(I64 | None)` or `Any val`. For an integer as large as a pointer, C got the integer itself. If C passed it back to Pony or used it as a pointer, the program could crash. With most other number types, both kinds of call didn't compile, or crashed the compiler.

These calls now compile, and C gets the same value as when you assign the argument to a variable of the parameter's type first and pass that. If your C function takes the number itself, a call that worked before now gives it a different value, and the compiler doesn't report that. Declare the parameter with the number's type:

```pony
// Before
use @set_id[None](id: Any val)

// After
use @set_id[None](id: U64)
```

If it takes an address and you have a `USize`, declare the parameter as `Pointer[None]`.

An argument after `...` has no declared type, so C still doesn't get the number if the argument is a union. To pass the number in `x` above, assign it to an `I64 box` variable first.

The compiler also crashed on some FFI calls that aren't valid, such as `@f[F64]()` when another call of the same function returns an `I64`. It now reports an error.
