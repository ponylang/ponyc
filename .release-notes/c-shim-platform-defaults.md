## Fix C shims compiled with the wrong defaults for the platform

`ponyc` compiled the C files in a package with different defaults than the C compiler of the platform.

**Math errors on Linux with glibc and on Windows.** C code that checked `errno` after a call to a math function such as `log` or `sqrt` could miss an error. `errno` is now set.

**`char` on ARM and RISC-V, except on macOS and Windows.** `char` was signed. It's now unsigned, as it is in the C libraries on those systems. C code that depends on a signed `char` behaves differently now:

- A `char` that holds the result of `getchar()` is never equal to `EOF`. Use an `int` for it.
- A `char` can't hold a negative number. Use a `signed char`.
- In the Pony declaration of a C function in a shim, a plain `char` now matches `U8` on these systems. It still matches `I8` on the others. To use one declaration everywhere, write `signed char` in the C code for `I8`, or `unsigned char` for `U8`:

```c
// Before
int to_int(char c) { return c; }

// After
int to_int(signed char c) { return c; }
```

```pony
use @to_int[I32](c: I8)
```

**Type punning on Windows.** In a release build, C code that wrote a value through a pointer to one type and read it through a pointer to another could get an old value. Microsoft's compiler allows this, and it works now.

**macOS.** Macros such as `TARGET_OS_OSX` weren't defined unless the file, or a header that it uses, included `TargetConditionals.h`. An `#if` could then pick the wrong branch without an error. Code that uses blocks, as many of Apple's APIs need, didn't compile. Both work now.
