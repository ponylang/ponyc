// `include` has headers with the same names as the ones that ponyc writes.
// `lib` has one beside its C file, which has to use `<export.h>` to skip that
// one.
use "cincludedir:include"
use lib = "lib"
use @sum_from_c[I64]()

primitive \c_api\ Calc
  fun go(x: I64): I64 => x + 1

actor Main
  new create(env: Env) =>
    env.out.print(@sum_from_c().string())
    env.out.print(lib.Lib.from_c().string())
