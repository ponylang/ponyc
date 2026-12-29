class PartialCaller
  fun example(obj: PartialReceiver): U32 =>
    let p = obj~foo(1)
    p(where b = 2)

  fun other(o: PartialReceiver) =>
    let p = o~bar()
    var b: U32 = 0
    b =   2
    p(b)
