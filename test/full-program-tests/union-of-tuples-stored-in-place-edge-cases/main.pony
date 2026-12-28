// Unions of tuples that are stored in place, where members differ only in
// capability, where a type parameter gives the same tuple twice, with machine
// words inside, in a behaviour that's called through an equivalent interface,
// and in type arguments that choose a method body or an iftype branch.

interface val I1
  fun f(): U8
interface val I2
  fun f(): U8
  fun g(): U8

primitive Two is (I1 & I2)
  fun f(): U8 => 1
  fun g(): U8 => 2
primitive One is I1
  fun f(): U8 => 3

class C
  var n: U64
  new create(n': U64) => n = n'

// The same tuple twice, through a type parameter.
primitive Twice[X: Any val]
  fun apply(a: Array[(X | (U64, U8))]): String =>
    try
      match a(0)?
      | (let n: U64, let b: U8) => n.string() + "," + b.string()
      else "else"
      end
    else "error" end

// Only the capability differs: ref and val, or iso and val.
class Holder
  let a: Array[((C ref, U8) | (C val, U8))] = a.create()
  let i: Array[((C iso, U8) | (C val, U8))] = i.create()
  fun ref add(c: C ref) => a.push((c, 1))
  fun ref addv(c: C val) => a.push((c, 2)); i.push((c, 3))
  fun ref addi(c: C iso) => i.push((consume c, 4))
  fun sum(): U64 =>
    var s: U64 = 0
    for t in a.values() do
      match t | (let c: C box, let k: U8) => s = (s * 10) + (c.n * k.u64()) end
    end
    s
  fun kinds(): String =>
    let s = String
    for t in i.values() do
      match t | (_, let k: U8) => s.append(k.string()) end
    end
    s.clone()

// Which body runs depends on the exact type argument, not on how it is stored.
trait Kind[A: Any #any]
  fun kind(): String => "other"
  fun kind(): String iftype A <: Array[(C val, U8)] => "val"
  fun branch(): String =>
    iftype A <: Array[(C val, U8)] then "val" else "other" end
class K[A: Any #any] is Kind[A]
  new create() => None

// Words and unions of words inside.
type Words is ((U8 ref, U32) | (U8 val, U32))
type WordOrNone is ((U8, (U16 | None)) | (U8, U16) | (U8, None))

// A behaviour called through an equivalent interface.
interface tag Receives
  be take(t: (I1, U32))
  be two(t: ((I2, U8) | (I1, U8)), k: U8)
actor Receiver
  let _out: OutStream
  new create(out: OutStream) => _out = out
  be take(t: ((I2, U32) | (I1, U32))) =>
    match t
    | (let i: I1, let n: U32) =>
      _out.print("took " + i.f().string() + "," + n.string())
    end

  be two(t: (I1, U8), k: U8) =>
    _out.print("two " + t._1.f().string() + "," + t._2.string() + ","
      + k.string())

primitive Partial
  fun f(t: ((I2, U32) | (I1, U32)), u: U32): U32 =>
    match t | (_, let n: U32) => n + u end

  fun pair[A: Any val, B: Any val](a: A, b: B): ((A, U8) | (B, U8)) => (a, 9)

actor Main
  new create(env: Env) =>
    let o = env.out
    let tw: Array[(U64, U8)] = [(7, 8)]
    o.print(Twice[(U64, U8)](tw))
    let h: Holder ref = Holder
    h.add(C(3)); h.addv(recover C(4) end); h.addi(recover C(5) end)
    o.print(h.sum().string() + " " + h.kinds())
    let k_val = K[Array[(C val, U8)]]
    let k_union = K[Array[((C ref, U8) | (C val, U8))]]
    o.print(k_val.kind() + " " + k_union.kind() + " " + k_val.branch() + " "
      + k_union.branch())
    let w: Array[Words] = [(U8(1), 2)]
    let w': Array[Words] box = w
    try
      match w'(0)?
      | (let a: U8 box, let b: U32) => o.print((a.u32() + b).string())
      end
    end
    let wn: Array[WordOrNone] = [(1, 2); (3, None)]
    for x in wn.values() do
      match x
      | (let a: U8, let b: U16) => o.print(a.string() + "," + b.string())
      | (let a: U8, None) => o.print(a.string() + ",None")
      end
    end
    let p = Partial~f((One, 10))
    o.print(p(5).string())
    match Partial.pair[Two, I1](Two, One)
    | (let i: I1, let n: U8) => o.print(i.f().string() + "," + n.string())
    end
    match Partial.pair[U8, U16](1, 2)
    | (let i: U8, let n: U8) => o.print("U8 " + i.string())
    | (let i: U16, let n: U8) => o.print("U16")
    end

    // Receiver prints too, so everything that Main prints has to come first.
    let r = Receiver(env.out)
    let r': Receives = r
    r'.take((One, 1))
    r'.take((Two, 2))
    r'.two((Two, 3), 4)
    r'.two((One, 5), 6)
