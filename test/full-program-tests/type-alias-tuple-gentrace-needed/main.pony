// Regression test for ponylang/ponyc#5195: a tuple sent through a
// single-level and a chained type alias to a (U64, U64) parameter. Both sends
// have to compile and run.

use @pony_exitcode[None](code: I32)

type _Pair is (U64, U64)
type _Middle is _Pair

actor Helper
  be receive(x: (U64, U64)) =>
    if (x._1 + x._2) == 3 then
      @pony_exitcode(1)
    end

actor Main
  new create(env: Env) =>
    let single: _Pair = (U64(1), U64(2))
    let chained: _Middle = (U64(1), U64(2))
    let h = Helper
    h.receive(chained)
    h.receive(single)
