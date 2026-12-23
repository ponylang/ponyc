// Each match and each call is accepted for type parameters. The compiler
// decides again for the types the program uses which case can match and which
// method a call uses. The compiler or the program crashes, or the program
// prints a wrong line, if it gives another answer then.

interface val Next[Q: Any val, R: Any val]
  fun first[X: Any val](): Next[X, R]
  fun swap(): Next[R, Q]
  fun name(): String

class val Impl[Q: Any val, R: Any val]
  new val create() => None
  fun first[X: Any val](): Impl[X, R] => Impl[X, R]
  fun swap(): Impl[R, Q] => Impl[R, Q]
  fun name(): String => "impl"

class val Other
  let text: String = "other"

class val TakesNext[A: Any val, B: Any val]
  new val create() => None
  fun f(x: Next[A, B]): Impl[A, B] => Impl[A, B]

class val TakesImpl[A: Any val, B: Any val]
  new val create() => None
  fun f(x: Impl[A, B]): Next[A, B] => x

class val EqNext[A: Any val, B: Any val]
  new val create() => None
  fun eq(x: Next[A, B]): Bool => true

class val EqImpl[A: Any val, B: Any val]
  new val create() => None
  fun eq(x: Impl[A, B]): Bool => false

class val EqTuple[A: Any val, B: Any val]
  new val create() => None
  fun eq(x: (Next[A, B], U8)): Bool => x._2 == 1

// GenericTakesNext can use the method of HasF, but not the one of OtherF.
interface val OtherF
  fun f(x: U8): U8

interface val HasF[A: Any val, B: Any val]
  fun f[Z: Any val](x: Impl[A, B]): Next[A, B]

class val GenericTakesNext[A: Any val, B: Any val]
  new val create() => None
  fun f[Z: Any val](x: Next[A, B]): Impl[A, B] => Impl[A, B]

class val SpecialImpl[A: Any val, B: Any val, X: Any val]
  new val create() => None
  fun f(): Any val => None
  fun f(): (U64, Impl[A, B]) iftype X <: U8 => (7, Impl[A, B])

class val SpecialNext[A: Any val, B: Any val, X: Any val]
  new val create() => None
  fun f(): Any val => None
  fun f(): (U64, Next[A, B]) iftype X <: U8 => (8, Impl[A, B])

interface val HasBound[A: Any val, B: Any val]
  fun f[T: Next[A, B]](t: T, x: (U64 | None)): String

interface val NoBound
  fun f[T: Any val](t: T, x: U64): String

class val BothBounds
  new val create() => None
  fun f[T: Any val](t: T, x: (U64 | None)): String =>
    match x
    | let u: U64 => u.string()
    | None => "none"
    end

// Plain needs two checks to become a Next: Turn to Plain, and Plain to Next.
// A direct check of Turn against Next can't show it, because Turn takes four
// steps to get back to its first order.
interface val Plain
  fun first[X: Any val](): Plain
  fun swap(): Plain
  fun name(): String

class val Turn[A: Any val, B: Any val, C: Any val, D: Any val]
  new val create() => None
  fun first[X: Any val](): Turn[B, C, D, A] => Turn[B, C, D, A]
  fun swap(): Turn[B, C, D, A] => Turn[B, C, D, A]
  fun name(): String => "turn"

primitive Show[A: Any val, B: Any val]
  fun apply(out: OutStream) =>
    let i = Impl[A, B]
    out.print("one case: " + one_case(i))
    out.print("union: " + union(i) + " " + union(Other))
    out.print("tuple: " + tuple((i, 1)))
    out.print("tuple in a union: " + tuple_in_union((i, 2)))
    out.print("as: " + try_as(i))
    out.print("call: " + call(TakesNext[A, B]) + " " + call(TakesImpl[A, B]))
    out.print("eq: " + equal(EqNext[A, B], i) + " " + equal(EqImpl[A, B], i))
    out.print("tuple value: " + tuple_value((i, 1)) + " " + tuple_value((i, 2)))
    out.print("intersection: " + intersection(GenericTakesNext[A, B]))
    out.print("special: " + special(SpecialImpl[A, B, U8]) + " " +
      special(SpecialNext[A, B, U8]))
    out.print("bound: " + bound(BothBounds, None) + " " + bound(BothBounds, 3))
    out.print("plain: " + plain(Turn[U8, U16, U32, U64]) + " " + plain(Other))
    out.print("convert: " + convert(Turn[U8, U16, U32, U64]).name())

  fun one_case(i: Impl[A, B]): String =>
    match \exhaustive\ i
    | let n: Next[A, B] => n.name()
    end

  fun union(i: (Impl[A, B] | Other)): String =>
    match \exhaustive\ i
    | let n: Next[A, B] => n.name()
    | let o: Other => o.text
    end

  fun tuple(i: (Impl[A, B], U8)): String =>
    match \exhaustive\ i
    | (let n: Next[A, B], let u: U8) => n.name() + u.string()
    end

  fun tuple_in_union(i: ((Impl[A, B], U8) | None)): String =>
    match \exhaustive\ i
    | (let n: Next[A, B], let u: U8) => n.name() + u.string()
    | None => "none"
    end

  fun try_as(i: (Impl[A, B] | Other)): String =>
    try (i as Next[A, B]).name() else "failed" end

  fun call(t: (TakesNext[A, B] | TakesImpl[A, B])): String =>
    t.f(Impl[A, B]).name()

  fun equal(t: (EqNext[A, B] | EqImpl[A, B]), i: Impl[A, B]): String =>
    match i
    | t => "equal"
    else
      "not equal"
    end

  fun tuple_value(i: (Impl[A, B], U8)): String =>
    match i
    | EqTuple[A, B] => "equal"
    else
      "not equal"
    end

  fun intersection(t: (GenericTakesNext[A, B] | (OtherF & HasF[A, B])))
    : String
  =>
    t.f[U8](Impl[A, B]).name()

  fun special(t: (SpecialImpl[A, B, U8] | SpecialNext[A, B, U8])): String =>
    (let u, let n) = t.f()
    u.string() + n.name()

  fun bound(t: (HasBound[A, B] & NoBound), x: (U64 | None)): String =>
    t.f[Impl[A, B]](Impl[A, B], x)

  fun plain(p: (Plain | Other)): String =>
    match \exhaustive\ p
    | let n: Next[A, B] => n.name()
    | let o: Other => o.text
    end

  fun convert(p: Plain): Next[A, B] => p

actor Main
  new create(env: Env) =>
    Show[U8, String](env.out)
