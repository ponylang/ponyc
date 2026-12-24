// The type that an inherited value pattern tests for is the one that the trait's
// eq takes, also if that's a type parameter of the trait, if another trait is in
// between, in an object literal or a lambda, and in an exhaustive match.

trait T[A: Any val]
  fun m(x: (A | String | U32)): String =>
    match x
    | this => "eq"
    else "else" end
  fun nested[B: Any val](x: ((A | B), B)): String =>
    match x
    | (this, _) => "eq"
    else "else" end
  fun eq(that: A): Bool
class C is T[U8]
  new create() => None
  fun eq(that: (U8 | String | U32)): Bool => true
class G[X: Any val] is T[X]
  new create() => None
  fun eq(that: Any box): Bool => true
class Tup is T[(U8, U16)]
  new create() => None
  fun eq(that: ((U8 | None), (U16 | None))): Bool => true
trait Base
  fun m(x: (U8 | U16)): String =>
    match x
    | this => "eq"
    else "else" end
  fun eq(that: U8): Bool
trait Mid is Base
  fun eq(that: (U8 | U16)): Bool
class Leaf is Mid
  new create() => None
  fun eq(that: Any box): Bool => true
trait Lit
  fun m(x: (U8 | U16)): String =>
    let o = object is Base
      fun eq(that: (U8 | U16)): Bool => true
    end
    let l = {(y: (U8 | U16))(s = this): String =>
      match y | s => "eq" else "else" end }
    o.m(x) + "/" + l(x)
  fun eq(that: U8): Bool
class LitC is Lit
  new create() => None
  fun eq(that: (U8 | U16)): Bool => true
primitive K1 is E
primitive K2 is E
trait val E
  fun m(x: (K1 | K2 | U8)): String =>
    match \exhaustive\ x
    | this => "this"
    | let a: K1 => "K1"
    | let b: K2 => "K2"
    | let c: U8 => "U8"
    end
  fun eq(that: E): Bool => this is that
primitive K3 is E
  fun eq(that: Any box): Bool => true
actor Main
  new create(env: Env) =>
    env.out.print(C.m(U8(1)) + "," + C.m("a") + "," + C.m(U32(1)))
    env.out.print(G[U8].m(U8(1)) + "," + G[U8].m("a") + "," + G[U8].m(U32(1)))
    env.out.print(G[String].m("a") + "," + G[String].m(U32(1)))
    env.out.print(Tup.m((U8(1), U16(1))) + "," + Tup.m("a"))
    env.out.print(C.nested[String]((U8(1), "a")) + "," + C.nested[String](("b", "a")))
    env.out.print(G[U8].nested[U16]((U8(1), 1)) + "," + G[U8].nested[U16]((U16(1), 1)))
    env.out.print(Leaf.m(U8(1)) + "," + Leaf.m(U16(1)))
    env.out.print(LitC.m(U8(1)) + "," + LitC.m(U16(1)))
    env.out.print(K1.m(K1) + "," + K1.m(K2) + "," + K1.m(U8(1)))
    env.out.print(K3.m(K1) + "," + K3.m(K2) + "," + K3.m(U8(1)))
