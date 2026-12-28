// Regression test for a memory leak in the search for the type of a tuple's
// element when the expected type is a type alias for a tuple.
//
// See ponylang/ponyc#5958.

use @pony_exitcode[None](code: I32)

type _Pair is (Array[U8] val, U8)

actor Main
  new create(env: Env) =>
    let p: _Pair = ([1; 2], 3)
    @pony_exitcode(1)
