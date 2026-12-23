class _UnwrittenNames
  new create(x: U32 = 0) => None
  fun dispose() => None

class _UnwrittenNamesUser
  fun demo(): None =>
    let a: _UnwrittenNames = _UnwrittenNames(1)
    let b: _UnwrittenNames = _UnwrittenNames
    let c = U32(3)
    let d = Array[U32]
    let f: {(String): U32} val = {(s: String): U32 => 1}
    with resource = _UnwrittenNames(2) do None end
