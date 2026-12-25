// The type checker treats a union of tuples as one of the tuples if the others
// are subtypes of it, so the union is stored in place, like that tuple. This
// reads and writes such unions through both types.

interface val I1
  fun f(): U8
interface val I2
  fun f(): U8
  fun g(): U8
class val One is I1
  let n: U8
  new val create(n': U8) => n = n'
  fun f(): U8 => n
class val Two is I2
  let n: U8
  new val create(n': U8) => n = n'
  fun f(): U8 => n
  fun g(): U8 => n + 100

// Equivalent to (I1, U32), because I2 is a subtype of I1.
type T is ((I2, U32) | (I1, U32))
type G[A: Any #any, B: Any #any] is ((A, U32) | (B, U32))
type Nested is (((I2, U32) | (I1, U32)), U8)
type Three is ((I2, U8, U64) | (I1, U8, U64) | (Two, U8, U64))
type WithAny is ((U8, U32) | (Any val, U32))
type Wide is ((U8, (U16 | None)) | ((U8 | None), (U16 | None)))
type Ptr is ((One, U32) | (Two, U32))
type PI1 is (I1, U32)
type PI2 is (I2, U32)
type POne is (One, U32)
type PTwo is (Two, U32)
type OrNone is ((I2, U32) | (I1, U32) | None)

class Cell[A: Any val]
  var a: A
  new create(a': A) => a = a'
  fun get(): A => a
  fun ref set(a': A): A^ => a = a'

trait Src
  fun one(): (I1, U32)
  fun two(x: (I1, U32)): U32
class Impl is Src
  new create() => None
  fun one(): G[I2, I1] => (Two(9), 10)
  fun two(x: G[I2, I1]): U32 =>
    match x | (let i: I1, let n: U32) => n + i.f().u32() end

primitive P
  fun show(t: T): String =>
    match t
    | (let i: I2, let n: U32) => "two " + i.g().string() + "," + n.string()
    | (let i: I1, let n: U32) => "one " + i.f().string() + "," + n.string()
    end
  fun whole[A: Any val](t: A): String =>
    match t
    | let p: PI2 => "I2 " + p._1.g().string() + "," + p._2.string()
    | let p: PI1 => "I1 " + p._1.f().string() + "," + p._2.string()
    else "else"
    end
  fun cast(t: T): String => try (t as (Two, U32))._2.string() else "error" end
  fun any(t: WithAny): String =>
    match t
    | (let a: U8, let n: U32) => "U8 " + a.string() + "," + n.string()
    | (let s: String, let n: U32) => s + "," + n.string()
    else "else"
    end
  fun wide(t: Wide): String =>
    match t
    | (let a: U8, let b: U16) => a.string() + "," + b.string()
    | (let a: U8, None) => a.string() + ",None"
    | (None, let b: U16) => "None," + b.string()
    else "None,None"
    end
  fun ptr(t: Ptr): String =>
    match t
    | let p: POne => "One " + p._2.string()
    | let p: PTwo => "Two " + p._2.string()
    end
  fun orn(t: OrNone): String =>
    match t
    | None => "None"
    | (let i: I2, let n: U32) => "two " + n.string()
    | (let i: I1, let n: U32) => "one " + n.string()
    end
  fun id[X: Any val](x: X): X => x

actor Main
  new create(env: Env) =>
    let o = env.out
    // Arrays, both directions.
    let a: Array[T] = Array[T]
    a.push((One(1), 2))
    let b: Array[(I1, U32)] = a
    b.push((Two(3), 4))
    try b(0)? = (Two(5), 6) end
    for t in a.values() do o.print(P.show(t)) end
    for t in b.clone().values() do
      o.print(t._1.f().string() + "," + t._2.string())
    end
    let c: Array[(I1, U32)] = [(One(7), 8)]
    let d: Array[T] = c
    d.push((Two(1), 1))
    try
      o.print(P.show(d.pop()?) + " " + d.size().string() + " "
        + c.size().string())
    end
    // Generics.
    let e: Cell[(I1, U32)] = Cell[G[I2, I1]]((Two(1), 2))
    o.print(e.get()._2.string())
    e.set((One(2), 3))
    o.print(e.get()._1.f().string() + "," + e.get()._2.string())
    o.print(P.show(P.id[T]((One(4), 5))) + " "
      + P.show(P.id[(I1, U32)]((Two(4), 5))))
    // Matches on a whole tuple.
    o.print(P.whole[T]((Two(1), 2)) + " " + P.whole[T]((One(1), 2)) + " "
      + P.whole[(I1, U32)]((Two(1), 2)))
    o.print(P.cast((Two(1), 2)) + " " + P.cast((One(1), 2)))
    // Nested, three members, Any, tuples with unions.
    let n: Array[Nested] = [((Two(1), 2), 3)]
    let n': Array[((I1, U32), U8)] = n
    n'.push(((One(4), 5), 6))
    for ((i, u), w) in n'.values() do
      o.print(i.f().string() + "," + u.string() + "," + w.string())
    end
    let th: Array[Three] = [(One(1), 2, 3); (Two(4), 5, 6)]
    let th': Array[(I1, U8, U64)] = th
    for (i, u, w) in th'.values() do
      o.print(i.f().string() + "," + u.string() + "," + w.string())
    end
    let an: Array[WithAny] = [(U8(1), 2); ("s", 3)]
    let an': Array[(Any val, U32)] = an
    an'.push((U8(4), 5)); an'.push((None, 6))
    for x in an.values() do o.print(P.any(x)) end
    let wi: Array[Wide] = [(1, 2); (3, None); (None, 4); (None, None)]
    let wi': Array[((U8 | None), (U16 | None))] = wi
    wi'.push((5, 6))
    for x in wi.values() do o.print(P.wide(x)) end
    // These stay pointers.
    o.print(P.ptr((One(1), 2)) + " " + P.ptr((Two(3), 4)))
    o.print(P.orn(None) + " " + P.orn((One(1), 2)) + " " + P.orn((Two(3), 4)))
    // A trait, lambdas, captures.
    let s: Src = Impl
    o.print(s.one()._2.string() + " " + s.two((One(5), 6)).string())
    let l = {(t: T): T => t}
    let l': {((I1, U32)): (I1, U32)} val = l
    o.print(l'((Two(3), 4))._2.string())
    let cap: T = (One(8), 9)
    o.print({()(cap): String => P.show(cap) }())
    // Identity and digestof.
    let x1: One = One(1)
    let t1: T = (x1, 2)
    let t2: (I1, U32) = t1
    o.print((t1 is t2).string() + " " + (t1 is (x1, U32(2))).string() + " "
      + (t1 is (x1, U32(3))).string() + " "
      + (digestof t1 == digestof t2).string())
