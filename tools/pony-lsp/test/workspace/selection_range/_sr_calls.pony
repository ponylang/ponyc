class _SrCalls
  let _f: U8 = 1
  let _long: U8 = 2

  fun demo(): U8 =>
    let yy: U8 = 3
    add(1, yy) // a comment
    add(_f, 1) // a comment
    add(yy where b = _f) // a comment
    add(
      _long,
      add(yy, _f) // )
    )

  fun value(): _Sr =>
    _Sr // a comment

  fun captured(count: U8): {(): U8} val =>
    {(): U8 => count + (if count == 1 then 2 else 3 end)}

  fun types(a: Array[U8], b: U8): U8 =>
    b

  fun add(a: U8, b: U8): U8 => a + b

class _Sr
