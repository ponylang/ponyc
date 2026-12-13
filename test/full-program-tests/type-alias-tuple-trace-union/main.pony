// Type alias elements inside dynamically traced tuples:
//
// 1. An outer tuple has an element that is a type alias for a tuple.
//
// 2. An outer tuple has an element that is a type alias for a union, which
//    contains another alias for a tuple.

type _Pair is (U64, U64)
type _Wrap is (_Pair | String)

actor Main
  var _direct: ((String, _Pair) | None) = None
  var _wrapped: ((String, _Wrap) | None) = None

  new create(env: Env) =>
    _direct = ("hello", (U64(1), U64(2)))
    _wrapped = ("world", (U64(3), U64(4)))
