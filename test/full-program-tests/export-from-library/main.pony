// The C code of each package calls `Calc_go`, for the `Calc` of that package.
// The directory for the program's own headers has `main` in its name, so a
// package called `main` is here too.
use one = "one"
use two = "two"
use other = "main"
use @main_from_c[I64]()

primitive \c_api\ Calc
  fun go(x: I64): I64 => x + 1

actor Main
  new create(env: Env) =>
    env.out.print(@main_from_c().string())
    env.out.print(one.One.from_c().string())
    env.out.print(two.Two.from_c().string())
    env.out.print(other.Other.from_c().string())
