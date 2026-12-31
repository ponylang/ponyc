use "structs"

use @printf[I32](fmt: Pointer[U8] tag, ...)

actor Main
  new create(env: Env) =>
    // The main package and a package that it uses go through the passes at
    // different times.
    let a: Array[S] = Array[S]
    env.exitcode(Values.pass_to_c() + GenericValues[U8].pass_to_c()
      + @printf("".cstring(), addressof a.values))
