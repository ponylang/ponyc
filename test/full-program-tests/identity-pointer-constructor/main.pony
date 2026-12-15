// `is` and `isnt` between a pointer and the result of a `Pointer` or
// `NullablePointer` constructor compare addresses.
struct S
  var x: U32 = 0

  new ref create() => None

actor Main
  new create(env: Env) =>
    let p = Pointer[U8]
    env.out.print((p is Pointer[U8]).string())
    env.out.print((p isnt Pointer[U8].create()).string())
    env.out.print(("abc".cpointer() is Pointer[U8]).string())
    env.out.print((p is Pointer[U16]).string())

    let s = S
    let none = NullablePointer[S].none()
    let some = NullablePointer[S](s)
    env.out.print((none is NullablePointer[S].none()).string())
    env.out.print((some is NullablePointer[S](s)).string())
    env.out.print((some is NullablePointer[S](S)).string())
    env.out.print((some is NullablePointer[S].none()).string())
    env.out.print((some isnt NullablePointer[S].none()).string())
