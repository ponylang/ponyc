// T has a group of behaviors. Two classes, a struct and an object literal
// override it with their own fun tag, with the guard false (T[U16]) or true
// (T[U8]). P inherits the fun tag of Q. Expects the overriding method in each
// call, also through T, and the guarded behavior for Act.
trait T[A: Any val]
  be ping(o: OutStream) => o.print("trait")
  be ping(o: OutStream) iftype A <: U8 => o.print("trait8")
class C is T[U16]
  new create() => None
  fun tag ping(o: OutStream) => o.print("class")
class D is T[U8]
  new create() => None
  fun tag ping(o: OutStream) => o.print("class8")
actor Act is T[U8]
  new create() => None
trait Q is T[U16]
  fun tag ping(o: OutStream) => o.print("middle")
primitive P is Q
struct S is T[U16]
  new create() => None
  fun tag ping(o: OutStream) => o.print("struct")
actor Main
  new create(env: Env) =>
    C.ping(env.out)
    D.ping(env.out)
    P.ping(env.out)
    S.ping(env.out)
    let a: T[U16] tag = C
    a.ping(env.out)
    let b: T[U8] tag = D
    b.ping(env.out)
    let literal =
      object is T[U16]
        fun tag ping(o: OutStream) => o.print("literal")
      end
    literal.ping(env.out)
    let p: T[U16] tag = P
    p.ping(env.out)
    Act.ping(env.out)
