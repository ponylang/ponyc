## Fix C code calling the wrong function instead of a `\c_api\` method

C code calls a method of a `\c_api\` type by a name such as `Math_add`, with the name you use the package by in front if the type is in a package that the program uses. If `ponyc` used the same name internally for something else in the program, C got that instead. In this program, `ponyc` had its own function called `P_box_go_Lib_f_ww`, for the method `go_Lib_f` of `P`:

```pony
// main.pony
use "P_box_go"

primitive P
  fun go_Lib_f(x: I64): I64 => x * 100

actor Main
  new create(env: Env) =>
    env.out.print(P.go_Lib_f(1).string())

// P_box_go/lib.pony
primitive \c_api\ Lib
  fun f_ww(x: I64): I64 => x + 1
```

A C call to `P_box_go_Lib_f_ww` ran `go_Lib_f` with the wrong arguments. In other programs, the names of internal functions and tables for things like garbage collection were the problem, and the program crashed or didn't link. C now calls the method.

The internal names look different because of this. Every name that starts with a type now has a `$` after that type, so `Main_tag_create_aoo` is `Main$tag_create_aoo`. You can see these names in a debugger or a profiler, for example, and in the errors for `\noalloc\` methods. If you use one in a sanitizer suppressions file, write `*` for each `$`, because a `$` ends a pattern there. The names that C code uses are the same as before.

One name can't change, because the runtime uses it: `Main_runtime_override_defaults_oo`. If `Main` is a `\c_api\` actor with an exported method called `runtime_override_defaults_oo`, C would call that method by the same name, so you now get an error. Give the method a different name.
