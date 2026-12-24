## Give each package its own C headers for `\c_api\` types

C code that `ponyc` compiles calls the methods of a `\c_api\` type through a generated header. Until now, all the headers of a program went into the output directory. The header for a package was named after the `use`, and the one for the program after the program. Only the program's own package could call its own `\c_api\` methods from C. If a package used the program's package, or two packages had the same name, C code didn't compile or a call could run the wrong function.

Each package with C files now gets its own headers, and they have new names:

- `export.h` is for the package's own `\c_api\` types. The functions are called `Type_method`. This works in every package, not only in the program's.
- `p_name_export.h` is for a package that it uses. The functions are called `p_name_Type_method`. The name is the one in the `use`, or the last part of the path if there isn't one.

You have to change C files that include the old headers.

Before:

```c
// In the program `calculator`, which has: use math = "mathlib"
#include "calculator_export.h"
#include "math_export.h"

int64_t twice(int64_t x)
{
  return Calc_add(x, math_Adder_add(x, 0));
}
```

After:

```c
#include "export.h"
#include "p_math_export.h"

int64_t twice(int64_t x)
{
  return Calc_add(x, p_math_Adder_add(x, 0));
}
```

A C file only gets the headers for its own package and for the packages that its own package uses. If it included the header of a package that's only used somewhere else in the program, add a `use` for that package.

`ponyc` writes the new headers in a directory for each package, such as `calculator.main.c_api`, in the output directory. The output directory itself is no longer a place where C files find headers. If you build in your source directory, add `*.c_api/` to `.gitignore`. On Linux, macOS and the BSDs, `ponyc` stops with an error if such a directory belongs to another user who doesn't also own the output directory, for example after a build with `sudo`. Delete the directory and build again.

Delete old headers for packages, such as `math_export.h`, from your output directory. If it's also the directory of your C files, they can still include an old header, and the program then doesn't link.

A `#include` in a C file finds the new headers before any file in a `cincludedir:` directory. A header there with the same name used to hide the generated one. If you have your own `export.h` in one, and the package has `\c_api\` types, give your file a different name. A file in the same directory as the C file still comes first. If that's an `export.h`, use `#include <export.h>` to get the generated one.

### C code that `ponyc` doesn't compile

The program's own `\c_api\` types still have a header in the output directory that's named after the program, such as `calculator_export.h`, and the names in it are the same as before. Only these functions have names that other C code can use. For a type in another package, `ponyc` no longer writes a header in the output directory. Add a `\c_api\` type alias in the program's package instead:

```pony
use math = "mathlib"

type \c_api\ Adder is math.Adder
```

The other C code then includes `calculator_export.h` and calls `Adder_add` instead of `math_Adder_add`.
