use "structs"

use @memcmp[I32](a: Pointer[None], b: Pointer[None], n: USize)

actor Main
  new create(env: Env) =>
    // The main package and a package that it uses go through the passes at
    // different times.
    let a: Array[S] = Array[S]
    env.exitcode((Values.compare()
      + @memcmp(addressof a.values, addressof a.values, 0)).i32())
