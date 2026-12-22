// A type name in parentheses is still the type when it is a receiver or is
// called, so the parentheses don't make an extra object.

class C
  let _out: OutStream

  new create(out: OutStream) =>
    _out = out
    _out.print("create")

  new other(out: OutStream) =>
    _out = out
    _out.print("other")

  fun apply(n: U8): U8 =>
    _out.print("apply")
    n

primitive P
  new create() => None
  fun apply(out: OutStream) => out.print("P.apply")
  fun get(out: OutStream) => out.print("P.get")

actor Main
  new create(env: Env) =>
    let out = env.out

    (C).create(out)
    ((C)).other(out)
    (C)(out)
    (C)(out)(1)
    let make = (C)~create(out)
    out.print("partial application")
    make()
    (P).get(out)
    (P)(out)

    // The parentheses hold a sequence, so `other` makes an object, and
    // `create`, called on that object, makes a second one.
    (out.print("sequence"); C.other(out)).create(out)
