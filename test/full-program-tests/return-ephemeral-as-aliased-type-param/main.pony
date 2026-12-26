// With A as C iso, A! is a C tag. With A as C val, it's a C val. An iso^ can be
// either, so a method can return one as an A!. The same goes for a trn^.
class C
  let n: U8
  new create(n': U8) => n = n'

primitive P
  fun of_iso[A: C iso](c: C iso): A! => consume c
  fun of_trn[A: C trn](c: C trn): A! => consume c
  fun of_send[A: C #send](c: C iso): A! => consume c
  fun viewed[A: C iso](c: C iso): ref->(A!) => consume c

actor Main
  new create(env: Env) =>
    let a = recover iso C(1) end
    let a_tag: C tag = a
    let a': C tag = P.of_iso[C iso](consume a)
    env.out.print((a_tag is a').string())

    let b: C box = P.of_trn[C trn](recover trn C(2) end)
    env.out.print(b.n.string())

    let c: C val = P.of_send[C val](recover iso C(3) end)
    env.out.print(c.n.string())

    let d = recover iso C(4) end
    let d_tag: C tag = d
    let d': C tag = P.viewed[C iso](consume d)
    env.out.print((d_tag is d').string())
