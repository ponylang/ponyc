actor \nodoc\ Main
  new create(env: Env) =>
    let alone = object is _Donor[U64] end
    let beside_signature = object is (_Signature & _Donor[U64]) end
    let other = object is _Donor[U8] end
    let a = beside_signature.get()
    let b = alone.get()
    let c = other.get()
    env.out.print((a is b).string())
    env.out.print((a is c).string())
    env.out.print(a(4).string())
    env.out.print(b(4).string())
    env.out.print(c(4).string())
