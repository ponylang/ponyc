primitive IB01Run
  fun apply(out: _SyncOut) =>
    let case_label = "identity-boxed-numeric-is-boxed-numeric"
    let u32_0_a: (Any | (U32, U32)) = U32(0)
    let u32_0_b: (Any | (U32, U32)) = U32(0)
    let u32_1: (Any | (U32, U32)) = U32(1)
    let u64_0: (Any | (U32, U32)) = U64(0)
    if (u32_0_a is u32_0_a) and (u32_0_a is u32_0_b) and
      (u32_0_a isnt u32_1) and (u32_0_a isnt u64_0)
    then
      out.exit(case_label, 1)
    end

class val IB02C

primitive IB02P

primitive _IB02Check
  """
  Return true if `is` yields `same` when comparing each form of `(x, 1)` with
  each form of `(y, 1)`. When `same` is true, also verify matching digests.
  Each form is boxed or unboxed, with a concrete or abstract first element.
  Pass `x` and `y` typed abstractly as `ex` and `ey`.
  """
  fun apply[A: Any val, B: Any val, E: Any val, F: Any val](
    x: A,
    y: B,
    ex: E,
    ey: F,
    same: Bool)
    : Bool
  =>
    let c: (A, U8) = (x, 1)
    let d: (B, U8) = (y, 1)
    let ec: (E, U8) = (ex, 1)
    let ed: (F, U8) = (ey, 1)
    let bc: Any val = c
    let bd: Any val = d
    let bec: Any val = ec
    let bed: Any val = ed
    let digest = digestof c

    ((c is d) == same) and ((c is ed) == same) and ((c is bd) == same) and
      ((c is bed) == same) and
      ((ec is d) == same) and ((ec is ed) == same) and
      ((ec is bd) == same) and ((ec is bed) == same) and
      ((bc is d) == same) and ((bc is ed) == same) and
      ((bc is bd) == same) and ((bc is bed) == same) and
      ((bec is d) == same) and ((bec is ed) == same) and
      ((bec is bd) == same) and ((bec is bed) == same) and
      ((bd is bec) == same) and ((bed is bc) == same) and
      ((ed is bc) == same) and ((d is bec) == same) and
      (not same or
        ((digest == digestof d) and (digest == digestof ec) and
          (digest == digestof ed) and (digest == digestof bc) and
          (digest == digestof bd) and (digest == digestof bec) and
          (digest == digestof bed)))

primitive IB02Run
  fun apply(env: Env, out: _SyncOut) =>
    let case_label = "identity-boxed-tuple-abstract-element"
    let n = env.args.size()
    let u8 = n.u8()
    let u64 = n.u64()
    let c1: IB02C = IB02C
    let c2: IB02C = IB02C

    if not _IB02Check[Bool, Bool, Any val, Any val](
      n == 1, n == 1, n == 1, n == 1, true)
    then
      out.exit(case_label, 2)
      return
    end
    if not _IB02Check[Bool, Bool, Any val, Any val](
      n == 1, n == 2, n == 1, n == 2, false)
    then
      out.exit(case_label, 3)
      return
    end
    if not _IB02Check[U8, U8, Any val, Any val](
      u8, u8, u8, u8, true)
    then
      out.exit(case_label, 4)
      return
    end
    if not _IB02Check[U8, U8, Any val, Any val](
      u8, u8 + 1, u8, u8 + 1, false)
    then
      out.exit(case_label, 5)
      return
    end
    if not _IB02Check[I16, I16, Any val, Any val](
      I16(-5), -(n.i16() + 4), I16(-5), -(n.i16() + 4), true)
    then
      out.exit(case_label, 6)
      return
    end
    if not _IB02Check[I16, I16, Any val, Any val](
      I16(-5), I16(5), I16(-5), I16(5), false)
    then
      out.exit(case_label, 7)
      return
    end
    if not _IB02Check[U32, U32, Any val, Any val](
      n.u32(), U32(1), n.u32(), U32(1), true)
    then
      out.exit(case_label, 8)
      return
    end
    if not _IB02Check[U32, U32, Any val, Any val](
      n.u32() + 0x1_0000, U32(1), n.u32() + 0x1_0000, U32(1), false)
    then
      out.exit(case_label, 9)
      return
    end
    if not _IB02Check[F32, F32, Any val, Any val](
      n.f32(), F32(1), n.f32(), F32(1), true)
    then
      out.exit(case_label, 10)
      return
    end
    if not _IB02Check[U64, U64, Any val, Any val](
      u64, U64(1), u64, U64(1), true)
    then
      out.exit(case_label, 11)
      return
    end
    if not _IB02Check[U64, U64, Any val, Any val](
      u64, U64(2), u64, U64(2), false)
    then
      out.exit(case_label, 12)
      return
    end
    if not _IB02Check[U128, U128, Any val, Any val](
      n.u128() << 100, U128(1) << 100, n.u128() << 100, U128(1) << 100, true)
    then
      out.exit(case_label, 13)
      return
    end
    if not _IB02Check[U128, U128, Any val, Any val](
      n.u128() << 100, U128(1), n.u128() << 100, U128(1), false)
    then
      out.exit(case_label, 14)
      return
    end
    if not _IB02Check[U8, I8, Any val, Any val](
      u8, n.i8(), u8, n.i8(), false)
    then
      out.exit(case_label, 15)
      return
    end
    if not _IB02Check[U8, U64, Any val, Any val](
      u8, u64, u8, u64, false)
    then
      out.exit(case_label, 16)
      return
    end
    if not _IB02Check[U64, I64, Any val, Any val](
      u64, n.i64(), u64, n.i64(), false)
    then
      out.exit(case_label, 17)
      return
    end

    if not _IB02Check[IB02C, IB02C, Any val, Any val](
      c1, c1, c1, c1, true)
    then
      out.exit(case_label, 18)
      return
    end
    if not _IB02Check[IB02C, IB02C, Any val, Any val](
      c1, c2, c1, c2, false)
    then
      out.exit(case_label, 19)
      return
    end
    if not _IB02Check[IB02P, IB02P, Any val, Any val](
      IB02P, IB02P, IB02P, IB02P, true)
    then
      out.exit(case_label, 20)
      return
    end
    if not _IB02Check[IB02P, None, Any val, Any val](
      IB02P, None, IB02P, None, false)
    then
      out.exit(case_label, 21)
      return
    end
    if not _IB02Check[IB02C, U64, Any val, Any val](
      c1, u64, c1, u64, false)
    then
      out.exit(case_label, 22)
      return
    end
    if not _IB02Check[U8, IB02C, Any val, Any val](
      u8, c1, u8, c1, false)
    then
      out.exit(case_label, 23)
      return
    end

    if not _IB02Check[(U64, U8), (U64, U8), Any val, Any val](
      (u64, U8(2)), (U64(1), U8(2)), (u64, U8(2)), (U64(1), U8(2)), true)
    then
      out.exit(case_label, 24)
      return
    end
    if not _IB02Check[(U64, U8), (U64, U8), Any val, Any val](
      (u64, U8(2)), (U64(1), U8(3)), (u64, U8(2)), (U64(1), U8(3)), false)
    then
      out.exit(case_label, 25)
      return
    end
    if not _IB02Check[(Any val, U8), (U64, U8), Any val, Any val](
      (u64, U8(2)), (U64(1), U8(2)), (u64, U8(2)), (U64(1), U8(2)), true)
    then
      out.exit(case_label, 26)
      return
    end
    if not _IB02Check[(Any val, U8), (U64, Any val), Any val, Any val](
      (u8, U8(2)), (U64(1), U8(2)), (u8, U8(2)), (U64(1), U8(2)), false)
    then
      out.exit(case_label, 27)
      return
    end
    if not _IB02Check[(U64, U8), (U64, U8, U8), Any val, Any val](
      (u64, U8(2)),
      (U64(1), U8(2), U8(3)),
      (u64, U8(2)),
      (U64(1), U8(2), U8(3)),
      false)
    then
      out.exit(case_label, 28)
      return
    end
    if not _IB02Check[(U64, U8), U64, Any val, Any val](
      (u64, U8(2)), u64, (u64, U8(2)), u64, false)
    then
      out.exit(case_label, 29)
      return
    end
    if not _IB02Check[U8, (U64, U8), Any val, Any val](
      u8, (u64, U8(2)), u8, (u64, U8(2)), false)
    then
      out.exit(case_label, 30)
      return
    end
    if not _IB02Check[(U64, U8), IB02C, Any val, Any val](
      (u64, U8(2)), c1, (u64, U8(2)), c1, false)
    then
      out.exit(case_label, 31)
      return
    end
    if not _IB02Check[((U8, IB02C), U8), ((U8, IB02C), U8), Any val, Any val](
      ((u8, c1), U8(2)),
      ((U8(1), c1), U8(2)),
      ((u8, c1), U8(2)),
      ((U8(1), c1), U8(2)),
      true)
    then
      out.exit(case_label, 32)
      return
    end
    if not _IB02Check[((U8, IB02C), U8), ((U8, IB02C), U8), Any val, Any val](
      ((u8, c1), U8(2)),
      ((U8(1), c2), U8(2)),
      ((u8, c1), U8(2)),
      ((U8(1), c2), U8(2)),
      false)
    then
      out.exit(case_label, 33)
      return
    end

    if not _IB02Check[U64, U64, (U64 | None), (U64 | None)](
      u64, U64(1), u64, U64(1), true)
    then
      out.exit(case_label, 34)
      return
    end
    if not _IB02Check[U64, U64, (U64 | None), (U64 | None)](
      u64, U64(2), u64, U64(2), false)
    then
      out.exit(case_label, 35)
      return
    end
    if not _IB02Check[U32, U32, (U32 | None), (U32 | None)](
      n.u32(), U32(1), n.u32(), U32(1), true)
    then
      out.exit(case_label, 36)
      return
    end
    if not _IB02Check[U32, U32, (U32 | None), (U32 | None)](
      n.u32(), U32(2), n.u32(), U32(2), false)
    then
      out.exit(case_label, 37)
      return
    end
    if not _IB02Check[U32, U32, (U32 | U64), (U32 | None)](
      n.u32(), U32(1), n.u32(), U32(1), true)
    then
      out.exit(case_label, 38)
      return
    end
    if not _IB02Check[(U64, U8), (U64, U8), ((U64, U8) | None),
      ((U64, U8) | None)](
      (u64, U8(2)), (U64(1), U8(2)), (u64, U8(2)), (U64(1), U8(2)), true)
    then
      out.exit(case_label, 39)
      return
    end
    if not _IB02Check[(U64, U8), (U64, U8), ((U64, U8) | None),
      ((U64, U8) | None)](
      (u64, U8(2)), (U64(1), U8(3)), (u64, U8(2)), (U64(1), U8(3)), false)
    then
      out.exit(case_label, 40)
      return
    end
    if not _IB02Check[U64, U64, Stringable val, Stringable val](
      u64, U64(1), u64, U64(1), true)
    then
      out.exit(case_label, 41)
      return
    end
    if not _IB02Check[U8, U8, Stringable val, Stringable val](
      u8, U8(2), u8, U8(2), false)
    then
      out.exit(case_label, 42)
      return
    end
    if not _IB02Check[String, U64, (String | None), (U64 | None)](
      "a", u64, "a", u64, false)
    then
      out.exit(case_label, 43)
      return
    end
    if not _IB02Check[String, (U64, U8), (String | None), ((U64, U8) | None)](
      "a", (u64, U8(2)), "a", (u64, U8(2)), false)
    then
      out.exit(case_label, 44)
      return
    end
    if not _IB02Check[U64, (U64, U8), (U64 | None), ((U64, U8) | None)](
      u64, (u64, U8(2)), u64, (u64, U8(2)), false)
    then
      out.exit(case_label, 45)
      return
    end

    let l: (U8, Any val, (Any val, U32)) = (1, u64, (n.u32(), 2))
    let bl: Any val = l
    let equal: Any val = (U8(1), u64, (n.u32(), U32(2)))
    let other: Any val = (U8(1), u64 + 1, (n.u32(), U32(2)))
    let other': Any val = (U8(1), u64, (n.u32() + 1, U32(2)))
    if
      (l isnt equal) or (equal isnt l) or
      (bl isnt equal) or (equal isnt bl) or
      (l is other) or (other is l) or (bl is other) or (other is bl) or
      (l is other') or (other' is l) or (bl is other') or (other' is bl)
    then
      out.exit(case_label, 46)
      return
    end

    out.exit(case_label, 1)

primitive IB03Run
  fun apply(out: _SyncOut) =>
    let case_label = "identity-boxed-tuple-is-boxed-tuple"
    let t1_a: (Any | (U32, U32) | (U64, U64)) = (U32(0), U32(0))
    let t1_b: (Any | (U32, U32) | (U64, U64)) = (U32(0), U32(0))
    let t2: (Any | (U32, U32) | (U64, U64)) = (U32(1), U32(0))
    let t3: (Any | (U32, U32) | (U64, U64)) = (U64(0), U64(0))
    if (t1_a is t1_a) and (t1_a is t1_b) and (t1_a isnt t2) and
      (t1_a isnt t3)
    then
      out.exit(case_label, 1)
    end

struct IB04S
  var a: U8 = 0

struct IB04G[A]
  var a: U8 = 0

class IB04C

type _IB04Id[X] is X

type _IB04U is
  ( ((Pointer[U32] tag, U8), U8)
  | ((Pointer[String] tag, U8), U8)
  | None )

type _IB04V is ((IB04S tag, U8) | (IB04C tag, U8))

primitive IB04Run
  fun apply(out: _SyncOut) =>
    let case_label = "identity-boxed-tuple-pointer-element"
    let s: IB04S tag = IB04S
    let s': IB04S tag = IB04S
    let c: IB04C tag = IB04C
    let bs: _IB04V = (s, 1)
    let bs': _IB04V = (s', 1)
    let bc: _IB04V = (c, 1)

    if ((s, U8(1)) isnt bs) or (bs isnt (s, U8(1))) then return end
    if ((c, U8(1)) isnt bc) or (bc isnt (c, U8(1))) then return end
    if (bs is bs') or (bs' is bs) or (bs is bc) or (bc is bs) then return end

    let g: IB04G[(None | String)] tag = IB04G[(None | String)]
    let g': IB04G[(String | None)] tag = g
    let bg: ((IB04G[(None | String)] tag, U8) | None) = (g, 1)
    let bg': ((IB04G[(String | None)] tag, U8) | None) = (g', 1)

    if ((g', U8(1)) isnt (g, U8(1))) or ((g', U8(1)) isnt bg) then return end
    if (bg' isnt bg) or (bg isnt bg') then return end

    let m: Pointer[U32] tag = Pointer[U32]
    let n: Pointer[String] tag = Pointer[String]
    let tm: (_IB04Id[(Pointer[_IB04Id[U32]] tag, U8)], U8) = ((m, 1), 1)
    let tn: (_IB04Id[(Pointer[_IB04Id[String]] tag, U8)], U8) = ((n, 1), 1)
    let am: _IB04U = tm
    let an: _IB04U = tn
    let bm: _IB04U = ((m, U8(1)), U8(1))
    let bn: _IB04U = ((n, U8(1)), U8(1))

    if (tm isnt am) or (tn isnt an) then return end
    if (am isnt bm) or (an isnt bn) then return end

    out.exit(case_label, 1)

primitive IB05Run
  fun apply(env: Env, out: _SyncOut) =>
    let case_label = "identity-boxed-wide-numbers"
    if not wide_64(env.args.size().u64()) then return end

    let n = env.args.size().u128()
    let a: (U128 | None) = n << 100
    let high: (U128 | None) = n << 101
    let low: (U128 | None) = (n << 100) + 1
    let same: (U128 | None) = n << 100

    if (a is high) or (a is low) or (a isnt same) then return end

    let i: Any val = n.i128() << 90
    let i_high: Any val = n.i128() << 91
    let i_same: Any val = n.i128() << 90

    if (i is i_high) or (i isnt i_same) then return end

    let u: Any val = n << 90
    if (u is i) or (i is u) then return end

    out.exit(case_label, 1)

  fun wide_64(n: U64): Bool =>
    let a: (U64 | None) = n << 40
    let high: (U64 | None) = n << 41
    let low: (U64 | None) = (n << 40) + 1
    let same: (U64 | None) = n << 40
    let i: Any val = n.i64() << 40
    let i_high: Any val = n.i64() << 41
    let i_same: Any val = n.i64() << 40
    let f: Any val = n.f64()
    let f_high: Any val = (n + 1).f64()
    let f_same: Any val = n.f64()

    (a isnt high) and (a isnt low) and (a is same) and
      (i isnt i_high) and (i is i_same) and (a isnt i) and
      (f isnt f_high) and (f is f_same)

primitive IB06Run
  fun apply(out: _SyncOut) =>
    let case_label = "identity-digestof-boxed-numeric"
    let boxed: (Any | (U32, U32)) = U32(5)
    let dg = digestof boxed
    if dg == 5 then
      out.exit(case_label, 1)
    end

actor IB07Tag

primitive IB07Run
  fun apply(env: Env, out: _SyncOut) =>
    let case_label = "identity-digestof-boxed-tuple"
    let a: IB07Tag = IB07Tag
    let boxed: (Any | (IB07Tag, Env)) = (a, env)
    let dg = digestof boxed
    if dg == ((digestof a) xor (digestof env)) then
      out.exit(case_label, 1)
    end

class IB08Cell
  let v: U64

  new ref create(v': U64) => v = v'

  fun get(): IB08Cell box => this

  fun part(): IB08Cell box ? => if v == 0 then error else this end

primitive IB08Id
  fun apply[A](a: A): A => consume a

primitive IB08Run
  fun apply(out: _SyncOut) =>
    let case_label = "identity-digestof-expression"
    let c = IB08Cell(1)
    let t = (U64(1), U64(2))
    let s = "abc"
    let a: Any val = t
    let u: (U64 | None) = U64(7)

    out.push(case_label, ((digestof c.get()) == (digestof c)).string())
    out.push(case_label, ((digestof (U64(1), U64(2))) == (digestof t)).string())
    out.push(case_label, ((digestof (U64(1), U64(2))) == (digestof a)).string())
    out.push(case_label, ((digestof (c.v + 1)) == (digestof U64(2))).string())
    out.push(case_label, ((digestof (c; s)) == (digestof s)).string())
    out.push(case_label, ((digestof if c.v == 1 then s else "x" end)
      == (digestof s)).string())
    out.push(case_label, ((digestof (try c.part()? else IB08Cell(2) end))
      == (digestof c)).string())
    out.push(case_label, ((digestof None) == (digestof None.create())).string())
    out.push(case_label, ((digestof if c.v == 1 then U64(7) else None end)
      == (digestof u)).string())
    out.push(case_label,
      ((digestof IB08Id[(U64, U64)](t)) == (digestof t)).string())
    out.push(case_label,
      ((digestof IB08Id[(U64 | None)](u)) == (digestof U64(7))).string())

primitive IB09Run
  fun apply(out: _SyncOut) =>
    let case_label = "identity-digestof-numeric"
    let value = U32(5)
    let dg = digestof value
    if dg == 5 then
      out.exit(case_label, 1)
    end

actor IB10Tag

primitive IB10Run
  fun apply(env: Env, out: _SyncOut) =>
    let case_label = "identity-digestof-tuple"
    let a: IB10Tag = IB10Tag
    let value = (a, env)
    let dg = digestof value
    if dg == ((digestof a) xor (digestof env)) then
      out.exit(case_label, 1)
    end

trait IB11TC
class IB11C is IB11TC
class IB11G[A]
struct IB11S[A]
  new create() => None

class val IB11Leaf
class val IB11Box[A]
type IB11One is (IB11Leaf | IB11Box[IB11One])
type IB11Two is (IB11Leaf | IB11Box[(IB11Leaf | IB11Box[IB11Two])])
type IB11Three is (IB11Leaf |
  IB11Box[(IB11Leaf | IB11Box[(IB11Leaf | IB11Box[IB11Three])])])

interface IB11I1
  fun foo_ib11(): U32

interface IB11I2
  fun foo_ib11(): U32

trait IB11Tr
class IB11D is IB11Tr

trait IB11TE[A: #any*]
class IB11E[A: #any*] is IB11TE[A]

type IB11CA is (IB11TC & Any ref)

class IB11H[A]
  fun make(): IB11G[A!] ref => IB11G[A!]
  fun make_struct(): IB11S[A!] => IB11S[A!]

class IB11K
  let c: IB11C = IB11C

  fun box same_c(x: IB11C box): Bool =>
    (c is x) and (x is c)

primitive IB11Run
  fun apply(out: _SyncOut) =>
    let case_label = "identity-equivalent-types"
    out.exit(case_label, check())

  fun check(): I32 =>
    let s: String = "a"
    let t: (ReadSeq[U8] & Stringable) = s
    if not (t is s) then return 1 end
    if not (s is t) then return 2 end

    let c: IB11C ref = IB11C
    let i: (IB11TC & Any ref) = c
    if not (i is c) then return 3 end
    if not (c is i) then return 4 end

    let n: (Stringable val & Any val) = None
    if not (n is None) then return 5 end

    let ca: IB11CA = c
    if not (ca is c) then return 6 end
    if not (c is ca) then return 7 end

    let ta: (ReadSeq[U8] val & Any val) = s
    if not (t is ta) then return 8 end

    let nested: ((ReadSeq[U8] val & Stringable val) & Any val) = s
    if not (nested is s) then return 9 end

    let k: IB11K ref = IB11K
    if not k.same_c(k.c) then return 10 end

    let g: IB11G[(String val | None)] ref = IB11G[(String val | None)]
    let h: IB11G[(None | String val)] ref = g
    if not (g is h) then return 11 end
    if not (h is g) then return 12 end

    let gc: IB11G[IB11TC] ref = IB11G[IB11TC]
    let gi: IB11G[(IB11TC & Any ref)] ref = gc
    if not (gc is gi) then return 13 end

    let g1: IB11G[IB11I1] ref = IB11G[IB11I1]
    let g2: IB11G[IB11I2] ref = g1
    if not (g1 is g2) then return 14 end

    let s1: IB11S[(None | String val)] = IB11S[(None | String val)]
    let s2: IB11S[(String val | None)] = s1
    if not (s1 is s2) then return 15 end

    let made = IB11H[String iso].make()
    let as_tag: IB11G[String tag] ref = made
    if not (made is as_tag) then return 30 end
    if not (as_tag is made) then return 31 end
    let a: Any ref = made
    match a
    | let _: IB11G[String iso] ref => return 29
    | let m: IB11G[String iso!] ref => if not (made is m) then return 16 end
    else
      return 17
    end

    let cb: IB11C box = c
    let any: Any ref = c
    if not (cb is any) then return 18 end
    if not (any is cb) then return 19 end

    let ct: IB11C tag = c
    if not (ct is any) then return 20 end

    let dr: IB11D ref = IB11D
    let db: IB11D box = dr
    let tr: IB11Tr ref = dr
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

    let d: IB11C ref = IB11C
    if i is d then return 26 end
    if d is i then return 27 end

    let other: IB11G[(None | String val)] ref = IB11G[(None | String val)]
    if g is other then return 28 end

    let made_struct = IB11H[String iso].make_struct()
    let struct_as_tag: IB11S[String tag] = made_struct
    if not (made_struct is struct_as_tag) then return 32 end

    let one: IB11G[IB11One] = IB11G[IB11One]
    let deep: Any ref = IB11G[IB11Two]
    if deep is one then return 38 end
    match (deep, deep)
    | (let two: IB11G[IB11Two] ref, let three: IB11G[IB11Three] ref) =>
      if not (two is three) then return 33 end
    else
      return 34
    end

    let two': IB11G[IB11Two] ref = IB11G[IB11Two]
    let two_as_any: Any ref = two'
    match two_as_any
    | let three_or_c: (IB11G[IB11Three] ref | IB11C ref) =>
      if not (two' is three_or_c) then return 35 end
      if not (three_or_c is two') then return 36 end
    else
      return 37
    end

    let connect: Any ref = IB11E[(None | IB11C iso)]
    let e: Any ref = IB11E[(IB11C iso | None)]
    let with_eph: Any ref = IB11E[(None | IB11C iso^)]
    if (connect is e) or (with_eph is e) then return 39 end
    match (e, e)
    | (let known: IB11E[(IB11C iso | None)] ref,
      let other': IB11TE[(None | IB11C iso)] ref) =>
      if not (known is other') then return 40 end
      if not (other' is known) then return 41 end
    else
      return 42
    end
    match e
    | let _: IB11TE[(None | IB11C iso^)] ref => return 43
    end

    0

primitive IB12Run
  fun apply(out: _SyncOut) =>
    let case_label = "identity-numeric-is-boxed-numeric"
    let boxed: (Any | (U32, U32)) = U32(0)
    if (U32(0) is boxed) and (U32(1) isnt boxed) and
      (U64(0) isnt boxed)
    then
      out.exit(case_label, 1)
    end

class IB13C1
class IB13C2

primitive IB13Run
  fun apply(out: _SyncOut) =>
    let case_label = "identity-object-is-object"
    let c1: Any = IB13C1
    let c2: Any = IB13C2
    if (c1 is c1) and (c1 isnt c2) then
      out.exit(case_label, 1)
    end

primitive IB14P1
class IB14W[X]

interface IB14I
  fun f_ib14(): IB14I
  fun o_ib14(): U32

interface IB14J
  fun z_ib14(): None
  fun o_ib14(): U32

trait IB14A
  fun f_ib14(): IB14A
  fun o_ib14(): U32

class IB14Q[X] is IB14A
  let _n: U32
  new create(n: U32) => _n = n
  fun f_ib14(): IB14Q[IB14W[X]] => IB14Q[IB14W[X]](_n + 1)
  fun o_ib14(): U32 => _n

primitive IB14Run
  fun apply(out: _SyncOut) =>
    let case_label = "identity-past-divergence-guard"
    let q = IB14Q[IB14P1](1)
    let a: IB14A = q
    let i: IB14I = a
    let u: (IB14I | IB14J) = a
    let b: IB14A = IB14Q[IB14P1](2)
    let other: IB14I = b

    if (q is i) and (i is q) and (q is u) and (u is q) and not (q is other)
    then
      out.exit(case_label, 1)
    else
      out.push(case_label, "q is i: " + (q is i).string())
    end

struct IB15S
  var x: U32 = 0

  new ref create() => None

primitive IB15Run
  fun apply(out: _SyncOut) =>
    let case_label = "identity-pointer-constructor"
    let p = Pointer[U8]
    out.push(case_label, (p is Pointer[U8]).string())
    out.push(case_label, (p isnt Pointer[U8].create()).string())
    out.push(case_label, ("abc".cpointer() is Pointer[U8]).string())
    out.push(case_label, (p is Pointer[U16]).string())

    let s = IB15S
    let none = NullablePointer[IB15S].none()
    let some = NullablePointer[IB15S](s)
    out.push(case_label, (none is NullablePointer[IB15S].none()).string())
    out.push(case_label, (some is NullablePointer[IB15S](s)).string())
    out.push(case_label, (some is NullablePointer[IB15S](IB15S)).string())
    out.push(case_label, (some is NullablePointer[IB15S].none()).string())
    out.push(case_label, (some isnt NullablePointer[IB15S].none()).string())

primitive IB16Run
  fun apply(out: _SyncOut) =>
    let case_label = "identity-tuple-different-types"
    let t: (Any val, U8) = (U8(0), 0)
    let a: ((Any val, U8) | None) = t
    let b: ((U8, U8) | None) = (0, 0)
    if a is b then
      out.exit(case_label, 1)
    end

primitive IB17Run
  fun apply(out: _SyncOut) =>
    let case_label = "identity-tuple-is-boxed-tuple"
    let boxed: (Any | (U32, U32) | (U64, U64)) = (U32(0), U32(0))
    if ((U32(0), U32(0)) is boxed) and ((U32(1), U32(0)) isnt boxed) and
      ((U64(0), U64(0)) isnt boxed)
    then
      out.exit(case_label, 1)
    end

primitive IB18Run
  fun apply(env: Env, out: _SyncOut) =>
    let case_label = "identity-tuple-is-tuple"
    let a: (Any, Any) = (U32(0), env)
    let b: (Any, Any) = (U32(1), this)
    if (a is a) and (a isnt b) then
      out.exit(case_label, 1)
    end

primitive IB19Run
  fun apply(out: _SyncOut) =>
    let case_label = "regression-4507-i128"
    let x: Any val = ("a", I128(42))
    match x
    | (let a: String, let b: (I128 | U128)) =>
      if b.string() != "42" then
        out.exit(case_label, 1); return
      end
    else
      out.exit(case_label, 1); return
    end
    out.push(case_label, "ok")

primitive IB20Run
  fun apply(out: _SyncOut) =>
    let case_label = "regression-4507-interface"
    let x: Any val = ("a", U8(1))
    match x
    | (let a: String, let b: Stringable) =>
      if b.string() != "1" then
        out.exit(case_label, 1); return
      end
    else
      out.exit(case_label, 1); return
    end
    out.push(case_label, "ok")

primitive IB21Run
  fun apply(out: _SyncOut) =>
    let case_label = "regression-4507-nested-tuple"
    let inner: (U8, U16) = (U8(1), U16(2))
    let x: Any val = ("a", inner)
    match x
    | (let a: String, let b: Any val) =>
      match b
      | (let c: U8, let d: U16) =>
        if (c == 1) and (d == 2) then
          out.push(case_label, "ok")
          return
        end
      end
    end

    out.exit(case_label, 1)

class val IB22Container
  var data: Any val
  new val create(data': Any val) =>
    data = data'

primitive IB22GetStringable
  fun val apply(p: IB22Container): String =>
    "Container(" +
      match p.data
      | let s: Stringable => s.string()
      | let p': IB22Container => IB22GetStringable(p')
      else
        "Non-Stringable"
      end +
    ")"

primitive IB22Run
  fun apply(out: _SyncOut) =>
    let case_label = "regression-4507-no-double-box"
    let arg = IB22Container((
        "abcd",
        IB22Container("1234")
      ))

    match arg.data
    | (let s: String, let p: (IB22Container | None)) =>
      if s != "abcd" then
        out.exit(case_label, 1)
        return
      end

      let inner =
        match p
        | let p_cv: IB22Container => IB22GetStringable(consume p_cv)
        else
          "non-Container"
        end

      if inner != "Container(1234)" then
        out.exit(case_label, 1); return
      end
    else
      out.exit(case_label, 1); return
    end
    out.push(case_label, "ok")

primitive IB23Run
  fun apply(out: _SyncOut) =>
    let case_label = "regression-4507-union"
    let x: Any val = ("a", U8(1))
    match x
    | (let a: String, let b: (U8 | U16)) =>
      if b.string() != "1" then
        out.exit(case_label, 1); return
      end
    else
      out.exit(case_label, 1); return
    end
    out.push(case_label, "ok")

primitive IB24Run
  fun apply(out: _SyncOut) =>
    let case_label = "tagged-ptr-any-val-match"
    let x: Any val = U32(42)

    let matched =
      match x
      | let u: U32 => u == 42
      else
        false
      end

    if matched then
      out.exit(case_label, 1)
    end

primitive IB25Run
  fun apply(out: _SyncOut) =>
    let case_label = "tagged-ptr-digestof"
    let a: (U32 | String) = U32(42)
    let b: (U32 | String) = U32(42)
    let c: (U32 | String) = U32(99)

    let da = digestof a
    let db = digestof b
    let dc = digestof c

    let same_ok = da == db
    let diff_ok = da != dc

    if same_ok and diff_ok then
      out.exit(case_label, 1)
    end

primitive IB26Run
  fun apply(out: _SyncOut) =>
    let case_label = "tagged-ptr-f32-roundtrip"
    let f32_box: (F32 | None) = F32(3.14)
    let normal_ok = match f32_box
    | let v: F32 => v == F32(3.14)
    else false
    end

    let negzero_box: (F32 | None) = F32.from_bits(0x80000000)
    let negzero_ok = match negzero_box
    | let v: F32 => v.bits() == 0x80000000
    else false
    end

    let inf_box: (F32 | None) = F32.max_value() * F32(2)
    let inf_ok = match inf_box
    | let v: F32 => v == (F32.max_value() * F32(2))
    else false
    end

    let nan_box: (F32 | None) = F32.from_bits(0x7FC00000)
    let nan_ok = match nan_box
    | let v: F32 => v.bits() == 0x7FC00000
    else false
    end

    if normal_ok and negzero_ok and inf_ok and nan_ok then
      out.exit(case_label, 1)
    end

primitive IB27Run
  fun apply(out: _SyncOut) =>
    let case_label = "tagged-ptr-identity-f32"
    let a: (F32 | None) = F32(3.14)
    let b: (F32 | None) = F32(3.14)
    let same_value = a is b

    let c: (F32 | None) = F32(0)
    let d: (F32 | None) = -F32(0)
    let diff_zero = c isnt d

    let e: (F32 | None) = F32(1.0)
    let f: (F32 | None) = F32(2.0)
    let diff_value = e isnt f

    let g: (F32 | None) = F32.from_bits(0x7FC00000)
    let h: (F32 | None) = F32.from_bits(0x7FC00000)
    let same_nan = g is h

    if same_value and diff_zero and diff_value and same_nan then
      out.exit(case_label, 1)
    end

type _IB28Pair is (U64, U64)
type _IB28Middle is _IB28Pair

primitive IB28Run
  fun apply(out: _SyncOut) =>
    let case_label = "type-alias-chained-digestof"
    let aliased: _IB28Middle = (U64(1), U64(2))
    let plain: (U64, U64) = (U64(1), U64(2))
    if (digestof aliased) == (digestof plain) then
      out.exit(case_label, 1)
    end

type _IB29Pair is (U64, U64)
type _IB29Middle is _IB29Pair
type _IB29Outermost is _IB29Middle

primitive IB29Run
  fun apply(out: _SyncOut) =>
    let case_label = "type-alias-chained-triple-digestof"
    let aliased: _IB29Outermost = (U64(1), U64(2))
    let plain: (U64, U64) = (U64(1), U64(2))
    if (digestof aliased) == (digestof plain) then
      out.exit(case_label, 1)
    end

class val _IB30C
  new val create() => None

primitive IB30Run
  """
  A tuple in a boxed tuple is stored in place if its type is known there, and as
  an object if it isn't. Both forms have to compare by their elements.
  """
  fun apply(out: _SyncOut) =>
    let case_label = "identity-nested-tuple-in-boxed-tuple"
    let a = _IB30C
    let b = _IB30C
    let in_place: Any val = (((U8(1), a), U64(2)), U8(3))
    let inner_object: Any val = (_any((_any((U8(1), a)), U64(2))), U8(3))
    let middle_object: Any val = (_any(((U8(1), a), U64(2))), U8(3))
    let leaf_object: Any val = ((_any((U8(1), a)), U64(2)), U8(3))
    let same = [as Any val: in_place; inner_object; middle_object; leaf_object]

    let other = [as Any val:
      (((U8(9), a), U64(2)), U8(3))
      (((U8(1), b), U64(2)), U8(3))
      (((U8(1), a), U64(9)), U8(3))
      (((U8(1), a), U64(2)), U8(9))
      (((U16(1), a), U64(2)), U8(3))
      ((_any((U8(1), b)), U64(2)), U8(3))
      (_any((_any((U8(9), a)), U64(2))), U8(3))
      // An inner tuple of another size.
      (((U8(1), a, a), U64(2)), U8(3))
      ((_any((U8(1), a, a)), U64(2)), U8(3))
      (((U8(1), a), U64(2), a), U8(3))
      // Something else in the place of an inner tuple.
      ((U8(1), U64(2)), U8(3))
      ((_any(U8(1)), U64(2)), U8(3))
      ((a, U64(2)), U8(3))
      ((_any(a), U64(2)), U8(3))
      (_any(U64(2)), U8(3))
      (None, U8(3))
    ]

    for (i, x) in same.pairs() do
      for (j, y) in same.pairs() do
        if x isnt y then
          out.push(case_label, "same " + i.string() + " " + j.string())
        end
      end

      if not _known(a, x) then
        out.push(case_label, "known same " + i.string())
      end

      for (j, y) in other.pairs() do
        if (x is y) or (y is x) then
          out.push(case_label, "other " + i.string() + " " + j.string())
        end
      end
    end

    for (j, y) in other.pairs() do
      if _known(a, y) then
        out.push(case_label, "known other " + j.string())
      end
    end

    out.exit(case_label, 1)

  fun _any(x: Any val): Any val => x

  fun _known(a: _IB30C, x: Any val): Bool =>
    (((U8(1), a), U64(2)), U8(3)) is x
