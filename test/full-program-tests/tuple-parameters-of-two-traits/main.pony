// The two traits' methods take tuples that are passed the same way. The methods
// of `C` and `A` take the tuple, or the tuple inside it, as `Any val`, so it
// gets boxed. The box must have the tuple type of the trait that the call goes
// through. In `same`, all the tuples are passed the same way.
class val Foo

trait val T1
  fun one(p: (String, U8)): String
  fun nested(a: U8, p: ((String, U8), U8)): String
  fun same(p: (String, U8)): String

trait val T2
  fun one(p: (Foo, U8)): String
  fun nested(a: U8, p: ((Foo, U8), U8)): String
  fun same(p: (Foo, U8)): String

class val C is (T1 & T2)
  fun one(p: Any val): String => Name(p)
  fun nested(a: U8, p: (Any val, U8)): String =>
    a.string() + " " + Name(p._1) + " " + p._2.string()
  fun same(p: (Any val, U8)): String => Name(p)

trait tag B1
  be one(p: (String, U8))
  be same(p: (String, U8))

trait tag B2
  be one(p: (Foo, U8))
  be same(p: (Foo, U8))

actor A is (B1 & B2)
  let _out: OutStream
  new create(out: OutStream) => _out = out
  be one(p: Any val) => _out.print(Name(p))
  be same(p: ((String | Foo), U8)) => _out.print(Name(p))

// One generic trait with two tuple types as its type argument.
trait val G[X: Any val]
  fun f(x: X): String

class val H is (G[(String, U8)] & G[(Foo, U8)])
  fun f(x: Any val): String => Name(x)

primitive Name
  fun apply(p: Any val): String =>
    match p
    | (let s: String, let n: U8) => "string " + s + " " + n.string()
    | (let f: Foo, let n: U8) => "foo " + n.string()
    else
      "?"
    end

actor Main
  new create(env: Env) =>
    let t1: T1 = C
    let t2: T2 = C
    env.out.print(t1.one(("a", 1)))
    env.out.print(t2.one((Foo, 2)))
    env.out.print(t1.nested(3, (("b", 4), 5)))
    env.out.print(t2.nested(6, ((Foo, 7), 8)))
    env.out.print(t1.same(("d", 11)))
    env.out.print(t2.same((Foo, 12)))

    let g1: G[(String, U8)] = H
    let g2: G[(Foo, U8)] = H
    env.out.print(g1.f(("e", 13)))
    env.out.print(g2.f((Foo, 14)))

    // One lambda as two function types.
    let l = {(p: Any val): String => Name(p) } val
    let l1: {((String, U8)): String} val = l
    let l2: {((Foo, U8)): String} val = l
    env.out.print(l1(("f", 15)))
    env.out.print(l2((Foo, 16)))

    let a = A(env.out)
    let b1: B1 = a
    let b2: B2 = a
    b1.one(("c", 9))
    b2.one((Foo, 10))
    b1.same(("g", 17))
    b2.same((Foo, 18))
