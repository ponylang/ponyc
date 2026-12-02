// Regression test for chained type aliases in tuple destructuring
// assignment (ponylang/ponyc#5195) and local type inference through
// chained type aliases (ponylang/ponyc#5199).

use @pony_exitcode[None](code: I32)

type _Pair is (U64, U64)
type _Middle is _Pair

actor Main
  new create(env: Env) =>
    let p: _Middle = (U64(1), U64(2))
    (let a, let b) = p
    if (a == 1) and (b == 2) then
      @pony_exitcode(1)
    end
