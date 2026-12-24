// `name-x` and `name_x` would have the same names in C, so one of them is used
// by another name. `sub` uses a different `util`, and has its own C code for
// it.
use "one/util"
use "sub"
use dash = "name-x"
use "name_x"
use @sum_from_c[I64]()

actor Main
  new create(env: Env) =>
    env.out.print((@sum_from_c() + Sub.from_c()).string())
    env.out.print((Calc.go(0) + Sub.go(0)).string())
