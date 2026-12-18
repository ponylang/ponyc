// Regression test for ponylang/ponyc#5195: a tuple sent to a behaviour whose
// parameter is a chained type alias of that tuple. The program has to compile
// and run.

use @pony_exitcode[None](code: I32)

type _Pair is (U64, U64)
type _Middle is _Pair

actor Helper
  be receive(x: _Middle) =>
    @pony_exitcode(1)

actor Main
  new create(env: Env) =>
    let h = Helper
    h.receive((U64(1), U64(2)))
