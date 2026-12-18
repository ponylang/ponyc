// Regression test for ponylang/ponyc#5195: an actor field whose type is a
// chained type alias of a tuple. The program has to compile and run.

use @pony_exitcode[None](code: I32)

type _Pair is (U64, U64)
type _Middle is _Pair

actor Main
  var _data: _Middle = (U64(0), U64(0))

  new create(env: Env) =>
    _data = (U64(1), U64(2))
    @pony_exitcode(1)
