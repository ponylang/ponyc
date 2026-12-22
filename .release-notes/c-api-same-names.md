## Reject two packages with the same C names

C code calls the methods of a `\c_api\` type through a generated header. The names of the header and its functions start with the name that the package is used by. If a program used two different packages with `\c_api\` types by the same name, for example `a/util` and `b/util`, the compiler accepted it. But it kept the header of only one of the packages, and a call from C could run the function of the other one.

The compiler now reports an error at each later `use`, even if no C code calls the functions. To fix it, use one of the packages by a different name.

Before:

```pony
// main.pony
use "a/util"
use "sub"

// sub/sub.pony
use "../b/util"
```

After:

```pony
// main.pony
use "a/util"
use "sub"

// sub/sub.pony
use b_util = "../b/util"
```

Change the C code for the renamed package too. It has to include `b_util_export.h` and call the functions that start with `b_util_`. If it still includes `util_export.h`, it gets the functions of the other package.

It's also an error if a function of both packages gets the same name in C. Characters that aren't valid in a C name become underscores, so the functions of `a-b` and `a_b` both start with `a_b_`. If both packages export a primitive named `Calc`, that's always an error, because every primitive has `eq` and `ne`.

The program's own header is named after the program, and its functions start with the name of the type. A package can't have the same header name or the same C function as the program either. For the header, you can also give the program a different name with `--bin-name`. If both `use`s are in packages you don't control, one of those packages has to change.
