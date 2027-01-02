// Each member of the union in the constraint of A has its own capability, and
// its own method accepts that one.
primitive IG46CapOf[X: Any #any]
  fun apply(): U32 =>
    iftype X <: Any val then 3 elseif X <: Any ref then 4
    elseif X <: Any box then 5 else 6 end

interface IG46RM
  fun ref m(): U32
interface IG46IM
  fun box m(): U32

class IG46S
  var k: U32 = 0
  fun box get(): U32 => k
  fun ref inc(): U32 => k = k + 1; k

class IG46C
  var n: U32 = 10
  let s: IG46S = IG46S
  fun ref m(): U32 => n = n + 1; n
  fun ref v(x: U32): U32 => n = n + x; n
  fun ref r(): IG46S => s.inc(); s
  fun tag t(): U32 => 1
  fun val w(): U32 => 30 + n
  fun ref cap(): U32 => 1
  fun ref g[X: (U8 | U16)](x: X): U32 => iftype X <: U8 then 8 else 16 end

class IG46D
  var n: U32 = 20
  let s: IG46S = IG46S
  fun box m(): U32 => n
  fun box v(x: U32): U32 => n + x
  fun box r(): this->IG46S => s
  fun box t(): U32 => 2 + n
  fun ref w(): U32 => n = n + 1; n
  fun box cap(): U32 =>
    IG46CapOf[this->IG46S ref]()
  fun box g[X: (U8 | U16)](x: X): U32 => iftype X <: U8 then 108 else 116 end

primitive IG46P[A: (IG46C ref | IG46D val)]
  fun f(x: A): U32 => x.m()
  fun v(x: A): U32 => x.v(5)
  fun r(x: A): U32 => x.r().get()
  fun cap(x: A): U32 => x.cap()
  fun chain(x: A): U32 => x.>m().>v(1).m()
  fun part(x: A): U32 =>
    let ff = x~v(7)
    ff()
  fun g(x: A): U32 => x.g[U16](1) + x.g[U8](1)
  fun fld(x: A): U32 => IG46H[A](x).f()

class IG46H[A: (IG46C ref | IG46D val)]
  let x: A
  new create(x': A) => x = x'
  fun ref f(): U32 => x.m()

primitive IG46Q[A: (IG46C iso | IG46D val)]
  fun f(x: A): U32 => x.m() + x.v(3)

primitive IG46R[A: (IG46RM ref | IG46IM val)]
  fun f(x: A): U32 => x.m()

primitive IG46T[A: (IG46C tag | IG46D #read)]
  fun f(x: A): U32 => x.t()

primitive IG46W[A: (IG46C val | IG46D ref)]
  fun f(x: A): U32 => x.w()

primitive IG46N
  fun f[A: Any #any](x: A): U32 =>
    iftype A <: (IG46C ref | IG46D val) then x.m() else 0 end
  fun g[A: ((IG46C ref | IG46D val) & Any #any)](x: A): U32 => x.m()
  fun h[A: (IG46C ref | IG46D val), B: (A | IG46D box)](x: B): U32 => x.m()

primitive IG46Run
  fun apply(out: _SyncOut) =>
    p(out, "f", IG46P[IG46C ref].f(IG46C), IG46P[IG46D val].f(IG46D), IG46P[(IG46C ref | IG46D val)].f(IG46C), IG46P[(IG46C ref | IG46D val)].f(IG46D))
    p(out, "v", IG46P[IG46C ref].v(IG46C), IG46P[IG46D val].v(IG46D), IG46P[(IG46C ref | IG46D val)].v(IG46C), IG46P[(IG46C ref | IG46D val)].v(IG46D))
    p(out, "r", IG46P[IG46C ref].r(IG46C), IG46P[IG46D val].r(IG46D), IG46P[(IG46C ref | IG46D val)].r(IG46C), IG46P[(IG46C ref | IG46D val)].r(IG46D))
    p(out, "cap", IG46P[IG46C ref].cap(IG46C), IG46P[IG46D val].cap(IG46D), IG46P[(IG46C ref | IG46D val)].cap(IG46C), IG46P[(IG46C ref | IG46D val)].cap(IG46D))
    p(out, "chain", IG46P[IG46C ref].chain(IG46C), IG46P[IG46D val].chain(IG46D), IG46P[(IG46C ref | IG46D val)].chain(IG46C), IG46P[(IG46C ref | IG46D val)].chain(IG46D))
    p(out, "part", IG46P[IG46C ref].part(IG46C), IG46P[IG46D val].part(IG46D), IG46P[(IG46C ref | IG46D val)].part(IG46C), IG46P[(IG46C ref | IG46D val)].part(IG46D))
    p(out, "g", IG46P[IG46C ref].g(IG46C), IG46P[IG46D val].g(IG46D), IG46P[(IG46C ref | IG46D val)].g(IG46C), IG46P[(IG46C ref | IG46D val)].g(IG46D))
    p(out, "fld", IG46P[IG46C ref].fld(IG46C), IG46P[IG46D val].fld(IG46D), IG46P[(IG46C ref | IG46D val)].fld(IG46C), IG46P[(IG46C ref | IG46D val)].fld(IG46D))
    p(out, "iso", IG46Q[IG46C iso].f(recover IG46C end), IG46Q[IG46D val].f(IG46D), IG46Q[(IG46C iso | IG46D val)].f(recover IG46C end), IG46Q[(IG46C iso | IG46D val)].f(IG46D))
    p(out, "intf", IG46R[IG46RM ref].f(IG46C), IG46R[IG46IM val].f(IG46D), IG46R[(IG46RM ref | IG46IM val)].f(IG46C), IG46R[(IG46RM ref | IG46IM val)].f(IG46D))
    p(out, "tag", IG46T[IG46C tag].f(IG46C), IG46T[IG46D val].f(IG46D), IG46T[IG46D ref].f(IG46D), IG46T[(IG46C tag | IG46D box)].f(IG46D))
    p(out, "val", IG46W[IG46C val].f(IG46C), IG46W[IG46D ref].f(IG46D), IG46W[(IG46C val | IG46D ref)].f(IG46C), IG46W[(IG46C val | IG46D ref)].f(IG46D))
    p(out, "nar", IG46N.f[IG46C ref](IG46C), IG46N.f[IG46D val](IG46D), IG46N.f[U8](1), IG46N.f[(IG46C ref | IG46D val)](IG46C))
    p(out, "isect", IG46N.g[IG46C ref](IG46C), IG46N.g[IG46D val](IG46D), IG46N.h[IG46C ref, IG46C ref](IG46C), IG46N.h[IG46D val, IG46D box](IG46D))

  fun p(out: _SyncOut, name: String, a: U32, b: U32, c: U32, d: U32) =>
    out.push("type-parameter-with-a-capability-per-member", name + " " +
      a.string() + " " + b.string() + " " + c.string() + " " + d.string())

// A call on a union can run the method of an iso member if that method gives
// something that is safe to move out of the iso. The other member gives a ref.
class IG50Name
  let size: U8 = 7

class IG50Counter
  var n: U8 = 0
  fun ref next(): U8 => n = n + 1; n
  fun ref add(x: U8): U8 => n = n + x; n

class IG50Names
  fun ref next(): (U8 | IG50Name ref) => IG50Name
  fun ref add(x: U8): (U8 | IG50Name ref) => IG50Name

type IG50Either is (IG50Counter iso | IG50Names ref)

primitive IG50Run
  fun apply(out: _SyncOut) =>
    p(out, "iso", next(recover IG50Counter end))
    p(out, "ref", next(IG50Names))
    p(out, "generic", generic[IG50Either](recover IG50Counter end))
    p(out, "set", set[IG50Either](recover IG50Counter end))

    // The iso can still be consumed as an iso after the calls.
    let c: IG50Either = recover IG50Counter end
    p(out, "add", c + 4)
    p(out, "after", c.next())
    match consume c
    | let i: IG50Counter iso => p(out, "val", val_of(consume i).n)
    end

  fun next(x: (IG50Names ref | IG50Counter iso)): (U8 | IG50Name ref) =>
    x.next()

  fun generic[A: IG50Either](x: A): (U8 | IG50Name ref) => x.next()

  fun set[A: (IG50Counter #any | IG50Names ref)](x: A): (U8 | IG50Name ref) =>
    iftype A <: IG50Either then x.next() else 0 end

  fun val_of(x: IG50Counter val): IG50Counter val => x

  fun p(out: _SyncOut, name: String, x: (U8 | IG50Name ref)) =>
    let text: String =
      match \exhaustive\ x
      | let n: U8 => "number " + n.string()
      | let n: IG50Name ref => "name " + n.size.string()
      end
    out.push("union-member-that-recovers", name + " " + text)
