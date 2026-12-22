// These packages have the same name, or names that differ only in a character
// that isn't valid in a C name. They compile because their headers and C
// functions have different names.
use "one/util"
use "sub"
use "name-x"
use "name_x"
use @sum_from_c[I64]()

actor Main
  new create(env: Env) =>
    env.out.print(@sum_from_c().string())
    env.out.print((Calc.go(0) + Sub.go(0)).string())
