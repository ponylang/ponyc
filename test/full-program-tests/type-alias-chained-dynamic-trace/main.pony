// A tuple in a union, so it is traced dynamically, with an element that is a
// chained alias for a tuple: the field type is `((String, _Middle) | None)`,
// and `_Middle` is an alias for `_Pair`, an alias for a tuple.

use @pony_exitcode[None](code: I32)

type _Pair is (U64, U64)
type _Middle is _Pair

actor Main
  var _field: ((String, _Middle) | None) = None

  new create(env: Env) =>
    _field = ("hello", (U64(1), U64(2)))
    @pony_exitcode(1)
