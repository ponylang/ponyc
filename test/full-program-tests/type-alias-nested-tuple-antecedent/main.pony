// Regression test for a memory leak in the search for the type of a tuple's
// element when a type alias unfolds to a union whose member is itself a type
// alias for a tuple.
//
// See ponylang/ponyc#5958.

use @pony_exitcode[None](code: I32)

type _Inner is (U32, Array[U8] val)
type _Outer is (_Inner | String)

actor Main
  new create(env: Env) =>
    let x: _Outer = (U32(10), [1; 2])
    @pony_exitcode(1)
