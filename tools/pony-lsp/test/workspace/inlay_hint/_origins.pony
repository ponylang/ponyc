class _HintOrigins
  fun /* gap */ foo(a: String /* gap */ val): String /* gap */ val =>
    let s /* gap */ : String /* gap */ val = "test"
    let t /* = */
      : String = "test"
    let u: Array[/* ] */ String] = [s]
    let b = "b"
    s + t + b + u.size().string() + a

  fun box bar() /* gap */ : None => None
  fun plain() => None
  fun box other(a: Array[String] ref): None val => None

  fun /* box */ comments(
    a: String val /* ) */ = ")")
    /* : None */ =>
    None

  fun \nodoc\ marked() => None
  fun \nodoc\ box explicit(): None val => None

  fun box nested(): None val =>
    let h = {()(x /* : */ = "str"): String val => x }
    h()

interface _BodylessHint
  fun f()
  fun box partial(x: _Later[U32]): None val
  fun box given(x: _Later[U32, String]): None val

class _Later[A: Any val, B: Any val = String]

class _NestedHint
  fun box apply(): None val =>
    let x: ({[A = String](A): None} | None) = None
    x

interface _LastHint
  fun box name(): String