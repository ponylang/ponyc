interface I1
  fun tag m(x: String): None
  fun box one() => None

interface I2
  be m(x: (String | None))
  fun box two() => None

// The other behaviors give R more than one kind of message.
actor R
  let _out: OutStream

  new create(out: OutStream) => _out = out

  be before(x: String) => _out.print("before")
  be m(x: (String | None)) => _out.print("got")
  be other(x: String) => _out.print("other")

  fun box one() => None
  fun box two() => None

primitive P
  fun f(x: (I1 tag & I2 tag)) => x.m("a")

actor Main
  new create(env: Env) =>
    let r = R(env.out)
    r.before("x")
    P.f(r)
    r.other("x")
