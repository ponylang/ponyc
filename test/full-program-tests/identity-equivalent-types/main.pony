use @pony_exitcode[None](code: I32)

// A value of an intersection of interfaces can be the same object as a value of
// a concrete type that provides each member. G[(String val | None)] and
// G[(None | String val)] are the same type, so their values can be the same
// object too. So are G[String iso!] and G[String tag]. G[Three] and G[Four]
// nest too deeply for the compiler to compare, but it can compare each of them
// with G[One], so a G[Three] can become a G[Four] through that. An
// E[(C iso | None)] is an Eph[(None | C iso^)] in the same way, through
// E[(None | C iso)]. Capabilities don't change identity either: C box and Any
// ref can be the same object, and U32 box and Any val can be the same value.

trait TC
class C is TC
class G[A]
struct S[A]
  new create() => None

class val Leaf
class val Box[A]
type One is (Leaf | Box[One])
type Three is (Leaf | Box[(Leaf | Box[(Leaf | Box[Three])])])
type Four is
  (Leaf | Box[(Leaf | Box[(Leaf | Box[(Leaf | Box[Four])])])])

interface I1
  fun foo(): U32

interface I2
  fun foo(): U32

trait Tr
class D is Tr

trait Eph[A]
class E[A] is Eph[A]

type CA is (TC & Any ref)

class H[A]
  fun make(): G[A!] ref => G[A!]
  fun make_struct(): S[A!] => S[A!]

class K
  let c: C = C

  fun box same_c(x: C box): Bool =>
    (c is x) and (x is c)

actor Main
  new create(env: Env) =>
    @pony_exitcode(check())

  fun ref check(): I32 =>
    let s: String = "a"
    let t: (ReadSeq[U8] & Stringable) = s
    if not (t is s) then return 1 end
    if not (s is t) then return 2 end

    let c: C ref = C
    let i: (TC & Any ref) = c
    if not (i is c) then return 3 end
    if not (c is i) then return 4 end

    let n: (Stringable val & Any val) = None
    if not (n is None) then return 5 end

    let ca: CA = c
    if not (ca is c) then return 6 end
    if not (c is ca) then return 7 end

    let ta: (ReadSeq[U8] val & Any val) = s
    if not (t is ta) then return 8 end

    let nested: ((ReadSeq[U8] val & Stringable val) & Any val) = s
    if not (nested is s) then return 9 end

    let k: K ref = K
    if not k.same_c(k.c) then return 10 end

    let g: G[(String val | None)] ref = G[(String val | None)]
    let h: G[(None | String val)] ref = g
    if not (g is h) then return 11 end
    if not (h is g) then return 12 end

    let gc: G[TC] ref = G[TC]
    let gi: G[(TC & Any ref)] ref = gc
    if not (gc is gi) then return 13 end

    let g1: G[I1] ref = G[I1]
    let g2: G[I2] ref = g1
    if not (g1 is g2) then return 14 end

    let s1: S[(None | String val)] = S[(None | String val)]
    let s2: S[(String val | None)] = s1
    if not (s1 is s2) then return 15 end

    let made = H[String iso].make()
    let as_tag: G[String tag] ref = made
    if not (made is as_tag) then return 30 end
    if not (as_tag is made) then return 31 end
    let a: Any ref = made
    match a
    | let _: G[String iso] ref => return 29
    | let m: G[String iso!] ref => if not (made is m) then return 16 end
    else
      return 17
    end

    let cb: C box = c
    let any: Any ref = c
    if not (cb is any) then return 18 end
    if not (any is cb) then return 19 end

    let ct: C tag = c
    if not (ct is any) then return 20 end

    let dr: D ref = D
    let db: D box = dr
    let tr: Tr ref = dr
    if not (db is tr) then return 21 end

    let u: U32 = 5
    let ub: U32 box = u
    let ut: U32 tag = u
    let av: Any val = u
    let abx: Any box = u
    if not (ub is av) then return 22 end
    if not (av is ub) then return 23 end
    if not (ut is abx) then return 24 end

    let f: F64 = 1.5
    let ft: F64 tag = f
    let fv: Any val = f
    if not (ft is fv) then return 25 end

    let d: C ref = C
    if i is d then return 26 end
    if d is i then return 27 end

    let other: G[(None | String val)] ref = G[(None | String val)]
    if g is other then return 28 end

    let made_struct = H[String iso].make_struct()
    let struct_as_tag: S[String tag] = made_struct
    if not (made_struct is struct_as_tag) then return 32 end

    let one: G[One] = G[One]
    let deep: Any ref = G[Three]
    if deep is one then return 38 end
    match (deep, deep)
    | (let three: G[Three] ref, let four: G[Four] ref) =>
      if not (three is four) then return 33 end
    else
      return 34
    end

    let three': G[Three] ref = G[Three]
    let three_as_any: Any ref = three'
    match three_as_any
    | let four_or_c: (G[Four] ref | C ref) =>
      if not (three' is four_or_c) then return 35 end
      if not (four_or_c is three') then return 36 end
    else
      return 37
    end

    let connect: Any ref = E[(None | C iso)]
    let e: Any ref = E[(C iso | None)]
    let with_eph: Any ref = E[(None | C iso^)]
    if (connect is e) or (with_eph is e) then return 39 end
    match (e, e)
    | (let known: E[(C iso | None)] ref, let eph: Eph[(None | C iso^)] ref) =>
      if not (known is eph) then return 40 end
      if not (eph is known) then return 41 end
    else
      return 42
    end

    0
