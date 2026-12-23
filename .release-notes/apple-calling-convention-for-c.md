## Fix C code compiled by ponyc using the wrong calling convention on Apple silicon

When compiling for Apple silicon Macs, `ponyc` compiled C code with a different calling convention from the one macOS uses. This affected C shims and calls that pass or return a struct with `\by_value\`.

A C shim that used `va_arg` failed to compile with "the embedded clang crashed". Other code compiled, but could get wrong values with no error. In a call with `\by_value\` structs, the C function could receive the wrong value for a small struct, for an argument that comes after one, or for an `I8`, `U8`, `I16` or `U16`. A shim could pass the wrong value for a small struct, a `char` or a `short` to a function in a C library, or return the wrong `char` or `short` to C library code that called it.

`ponyc` now uses Apple's calling convention for this code. If you worked around the problem with `--abi=darwinpcs`, you no longer need it.

With Apple's calling convention, your Pony declaration of a C shim has to match the size and signedness of each C parameter that's smaller than an `int`. If C calls a Pony function that returns a value that small, the function's result type has to match the C type in the same way. If you use `U8` for a C `char`, for example, C can now get a positive number where it used to get a negative one. If you use `I32` for a C `short`, C can now get a number that doesn't fit in a `short`. For an argument, this happens only in an optimized build. For a result, it also happens with `--debug`. C libraries already behaved this way. Declare a `char` as `I8`, a `short` as `I16` and a `bool` as `Bool`:

```pony
// int to_int(char c) { return c; }

// Before
use @to_int[I32](c: U8)

// After
use @to_int[I32](c: I8)
```

On 32-bit Arm and RISC-V, an optimized program could also get a number outside the range of the declared type from a `\by_value\` call. This happened if the C function returns a `char` or a `short` and your declaration has the wrong signedness. For example, with `U8` for a C function that returns a `signed char`, `.u32()` on the result could give 4294967240 instead of 200. The result is now always in the range of its declared type.

A `\by_value\` call declared to return `Bool` can also give a different result now if the C function returns a number instead of a `bool`. On x86-64, for example, a C function that returns 2 gave `true` before and gives `false` now. Declare the result as the number's type, such as `U8`, and compare it with 0.
