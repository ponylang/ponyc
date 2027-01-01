class _NeedsArgument
  new create(x: U32) => None
  fun f(): U32 => 1

class _NoCreate
  new make() => None
  fun create(): U32 => 1
  fun f(): U32 => 1

actor Main
  new create(env: Env) =>
    let pair: _Pair = (1, 2)
    pair._3
    _NeedsArgument.f()
    _NoCreate.create()
    _NoCreate.f()
    let undefined_capture = {()(missing) => None }

type _Pair is (U8, U8)
