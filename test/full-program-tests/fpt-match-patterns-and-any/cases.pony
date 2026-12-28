type MA01Pair is ((U8, String) | (U16, String))
type MA01Named is (MA01Pair, String)

primitive MA01F
  fun wide(t: ((U8 | U16), String)): String =>
    let first = match t._1
      | let a: U8 => a.string()
      | let b: U16 => "wide " + b.string()
      end
    first + "," + t._2

  fun apply(x: Any val): String =>
    match x
    | let t: MA01Named => wide(t._1) + " " + t._2
    else "else"
    end

primitive MA01Run
  fun apply(out: _SyncOut) =>
    let case_label = "match-captured-element-in-another-layout"
    let small: ((U8 | U16 | None), String) = (U8(6), "seven")
    let large: ((U8 | U16 | None), String) = (U16(300), "four")
    let none: ((U8 | U16 | None), String) = (None, "eight")
    for v in [as ((U8 | U16 | None), String): small; large; none].values() do
      let boxed: Any val = v
      out.push(case_label, MA01F((boxed, "five")))
      out.push(case_label, MA01F((v, "six")))
    end

class MA02Counter
  var n: U64 = 42

trait MA02Same
  fun matches(x: (MA02Same box | MA02Counter tag)): Bool =>
    match x
    | this => true
    else
      false
    end

  fun eq(that: MA02Same box): Bool => true

class MA02Reads is MA02Same
  let _env: Env
  new create(env: Env) => _env = env

  fun eq(that: (MA02Same box | MA02Counter box)): Bool =>
    match that
    | let c: MA02Counter box => _env.exitcode(1)
    end
    true

interface MA02EqByte
  fun eq(that: U8): Bool

trait MA02Generic[A: MA02EqByte #read]
  fun matches(x: (U8 | MA02Counter tag), a: A): Bool =>
    match x
    | a => true
    else
      false
    end

class MA02ReadsByte
  let _env: Env
  new create(env: Env) => _env = env

  fun eq(that: (U8 | MA02Counter box)): Bool =>
    match that
    | let c: MA02Counter box => _env.exitcode(7)
    end
    true

class MA02UsesReadsByte is MA02Generic[MA02ReadsByte]
  new create() => None

trait MA02TakesByte
  fun matches(x: (U8 | U16 | String)): Bool =>
    match x
    | this => true
    else
      false
    end

  fun eq(that: U8): Bool

class MA02NumberOrString is MA02TakesByte
  new create() => None
  fun eq(that: (U8 | U16 | String)): Bool => true

class MA02Anything is MA02TakesByte
  new create() => None
  fun eq(that: Any box): Bool => true

primitive MA02Run
  fun apply(env: Env, out: _SyncOut) =>
    let case_label = "match-inherited-value-pattern"
    let reads = MA02Reads(env)
    if reads.matches(MA02Counter) then out.exit(case_label, 2); return end
    if not reads.matches(MA02Reads(env)) then
      out.exit(case_label, 3)
      return
    end

    for n in [as MA02TakesByte: MA02NumberOrString; MA02Anything].values() do
      if not n.matches(U8(1)) then out.exit(case_label, 4); return end
      if n.matches(U16(1)) then out.exit(case_label, 5); return end
      if n.matches("1") then out.exit(case_label, 6); return end
    end

    let generic = MA02UsesReadsByte
    if generic.matches(MA02Counter, MA02ReadsByte(env)) then
      out.exit(case_label, 8)
      return
    end
    if not generic.matches(U8(1), MA02ReadsByte(env)) then
      out.exit(case_label, 9)
      return
    end
    out.push(case_label, "ok")

trait MA03T[A: Any val]
  fun m(x: (A | String | U32)): String =>
    match x
    | this => "eq"
    else "else" end
  fun nested[B: Any val](x: ((A | B), B)): String =>
    match x
    | (this, _) => "eq"
    else "else" end
  fun eq(that: A): Bool
class MA03C is MA03T[U8]
  new create() => None
  fun eq(that: (U8 | String | U32)): Bool => true
class MA03G[X: Any val] is MA03T[X]
  new create() => None
  fun eq(that: Any box): Bool => true
class MA03Tup is MA03T[(U8, U16)]
  new create() => None
  fun eq(that: ((U8 | None), (U16 | None))): Bool => true
trait MA03Base
  fun m(x: (U8 | U16)): String =>
    match x
    | this => "eq"
    else "else" end
  fun eq(that: U8): Bool
trait MA03Mid is MA03Base
  fun eq(that: (U8 | U16)): Bool
class MA03Leaf is MA03Mid
  new create() => None
  fun eq(that: Any box): Bool => true
trait MA03Lit
  fun m(x: (U8 | U16)): String =>
    let o = object is MA03Base
      fun eq(that: (U8 | U16)): Bool => true
    end
    let l = {(y: (U8 | U16))(s = this): String =>
      match y | s => "eq" else "else" end }
    o.m(x) + "/" + l(x)
  fun eq(that: U8): Bool
class MA03LitC is MA03Lit
  new create() => None
  fun eq(that: (U8 | U16)): Bool => true
primitive MA03K1 is MA03E
primitive MA03K2 is MA03E
trait val MA03E
  fun m(x: (MA03K1 | MA03K2 | U8)): String =>
    match \exhaustive\ x
    | this => "this"
    | let a: MA03K1 => "K1"
    | let b: MA03K2 => "K2"
    | let c: U8 => "U8"
    end
  fun eq(that: MA03E): Bool => this is that
primitive MA03K3 is MA03E
  fun eq(that: Any box): Bool => true
primitive MA03Run
  fun apply(out: _SyncOut) =>
    let case_label = "match-inherited-value-pattern-generic-trait"
    out.push(case_label, MA03C.m(U8(1)) + "," + MA03C.m("a") + "," +
      MA03C.m(U32(1)))
    out.push(case_label, MA03G[U8].m(U8(1)) + "," + MA03G[U8].m("a") + "," +
      MA03G[U8].m(U32(1)))
    out.push(case_label, MA03G[String].m("a") + "," + MA03G[String].m(U32(1)))
    out.push(case_label, MA03Tup.m((U8(1), U16(1))) + "," + MA03Tup.m("a"))
    out.push(case_label, MA03C.nested[String]((U8(1), "a")) + "," +
      MA03C.nested[String](("b", "a")))
    out.push(case_label, MA03G[U8].nested[U16]((U8(1), 1)) + "," +
      MA03G[U8].nested[U16]((U16(1), 1)))
    out.push(case_label, MA03Leaf.m(U8(1)) + "," + MA03Leaf.m(U16(1)))
    out.push(case_label, MA03LitC.m(U8(1)) + "," + MA03LitC.m(U16(1)))
    out.push(case_label, MA03K1.m(MA03K1) + "," + MA03K1.m(MA03K2) + "," +
      MA03K1.m(U8(1)))
    out.push(case_label, MA03K3.m(MA03K1) + "," + MA03K3.m(MA03K2) + "," +
      MA03K3.m(U8(1)))

trait MA04FromTypeArg
  fun matches[A: Any val](x: A): String =>
    match x | this => "eq" else "else" end
  fun eq(that: (U8, Bool)): Bool

class MA04TypeArg is MA04FromTypeArg
  new create() => None
  fun eq(that: ((U8 | None), Bool)): Bool => true

trait MA04FromResult
  fun get(): Any val
  fun matches(): String => match get() | this => "eq" else "else" end
  fun eq(that: (U8, Bool)): Bool

class MA04WideResult is MA04FromResult
  new create() => None
  fun get(): ((U8 | None), Bool) => (U8(1), true)
  fun eq(that: ((U8 | None), Bool)): Bool => true

class MA04SameResult is MA04FromResult
  new create() => None
  fun get(): (U8, Bool) => (1, true)
  fun eq(that: ((U8 | None), Bool)): Bool => true

primitive MA04Run
  fun apply(out: _SyncOut) =>
    let case_label = "match-inherited-value-pattern-needing-layout-change"
    let wide: ((U8 | None), Bool) = (U8(1), true)
    out.push(case_label, MA04TypeArg.matches[((U8 | None), Bool)](wide))
    out.push(case_label, MA04TypeArg.matches[(U8, Bool)]((1, true)))
    out.push(case_label, MA04WideResult.matches())
    out.push(case_label, MA04SameResult.matches())

trait MA05T
  fun one(x: (U8 | U16)): String =>
    match x
    | (this) => "eq"
    else "else" end
  fun seq(x: (U8 | U16)): String =>
    match x
    | (None; this) => "eq"
    else "else" end
  fun seq_in(x: ((U8 | U16), String)): String =>
    match x
    | ((None; this), "x") => "eq"
    else "else" end
  fun one_in(x: ((U8 | U16), String)): String =>
    match x
    | ((this), ("x")) => "eq"
    else "else" end
  fun deep(x: (String, ((U8 | U16), (U8 | U16)))): String =>
    match x
    | ("x", ((this), this)) => "eq"
    else "else" end
  fun mixed(x: ((U8 | U16), (U8 | U16))): String =>
    match x
    | (let a: U8, this) => "cap"
    | (this, let b: U16) => "eq and cap"
    | (_, this) => "dc"
    else "else" end
  fun behind_any(x: Any val): String =>
    match x
    | (this, this) => "pair"
    | this => "one"
    else "else" end
  fun guarded(x: (U8 | U16), g: Bool): String =>
    match x
    | this if g => "guard"
    | this => "eq"
    else "else" end
  fun eq(that: U8): Bool
class MA05C is MA05T
  new create() => None
  fun eq(that: (U8 | U16)): Bool => true
primitive MA05P is MA05T
  fun eq(that: Any box): Bool => true
primitive MA05Run
  fun apply(out: _SyncOut) =>
    let case_label = "match-inherited-value-pattern-shapes"
    for t in [as MA05T box: MA05C; MA05P].values() do
      let s = recover String end
      s.append(t.one(U8(1)) + "," + t.one(U16(1)) + " | ")
      s.append(t.seq(U8(1)) + "," + t.seq(U16(1)) + " | ")
      s.append(t.seq_in((U8(1), "x")) + "," + t.seq_in((U16(1), "x")) + " | ")
      s.append(t.one_in((U8(1), "x")) + "," + t.one_in((U16(1), "x")) + " | ")
      s.append(t.deep(("x", (U8(1), U8(1)))) + "," +
        t.deep(("x", (U8(1), U16(1)))) + "," + t.deep(("x", (U16(1), U8(1)))) +
          " | ")
      s.append(t.mixed((U8(1), U8(1))) + "," + t.mixed((U8(1), U16(1))) + "," +
        t.mixed((U16(1), U8(1))) + "," + t.mixed((U16(1), U16(1))) + " | ")
      s.append(t.behind_any((U8(1), U8(1))) + "," +
        t.behind_any((U8(1), U16(1))) + "," + t.behind_any(U8(1)) + "," +
          t.behind_any(U16(1)) + "," + t.behind_any("a") + " | ")
      s.append(t.guarded(U8(1), true) + "," + t.guarded(U8(1), false) + "," +
        t.guarded(U16(1), true))
      out.push(case_label, consume s)
    end

trait MA06TakesTuple
  fun matches(x: ((U8, U16) | (U16, U8) | U8)): Bool =>
    match x
    | this => true
    else
      false
    end

  fun matches_whole(x: (U8, U16)): Bool =>
    match x
    | this => true
    else
      false
    end

  fun eq(that: (U8, U16)): Bool

class MA06Boxed is MA06TakesTuple
  new create() => None
  fun eq(that: ((U8 | None), (U16 | None))): Bool =>
    match that
    | (let a: U8, let b: U16) => (a == 1) and (b == 2)
    else
      false
    end

class MA06Either is MA06TakesTuple
  new create() => None
  fun eq(that: ((U8, U16) | (U16, U8))): Bool =>
    match that
    | (let a: U8, let b: U16) => (a == 1) and (b == 2)
    else
      true
    end

class MA06Anything is MA06TakesTuple
  new create() => None
  fun eq(that: Any box): Bool => true

trait MA06InTuple
  fun matches(x: (((U8 | U16), ((U8 | U16), String)) | None)): Bool =>
    match x
    | (this, (this, "x")) => true
    else
      false
    end

  fun eq(that: U8): Bool

class MA06Wider is MA06InTuple
  new create() => None
  fun eq(that: (U8 | U16)): Bool =>
    match that
    | let a: U8 => a == 3
    | let b: U16 => true
    end

primitive MA06Run
  fun apply(out: _SyncOut) =>
    let case_label = "match-inherited-value-pattern-tuple"
    for t in [as MA06TakesTuple: MA06Boxed; MA06Either
      MA06Anything].values() do
      if not t.matches((U8(1), U16(2))) then out.exit(case_label, 1); return end
      if t.matches((U16(1), U8(2))) then out.exit(case_label, 2); return end
      if t.matches(U8(1)) then out.exit(case_label, 3); return end
      if not t.matches_whole((1, 2)) then out.exit(case_label, 4); return end
    end

    if MA06Boxed.matches((U8(1), U16(3))) then
      out.exit(case_label, 5)
      return
    end

    let w = MA06Wider
    if not w.matches((U8(3), (U8(3), "x"))) then
      out.exit(case_label, 6)
      return
    end
    if w.matches((U8(3), (U8(4), "x"))) then out.exit(case_label, 7); return end
    if w.matches((U8(3), (U16(3), "x"))) then
      out.exit(case_label, 8)
      return
    end
    if w.matches((U16(3), (U8(3), "x"))) then
      out.exit(case_label, 9)
      return
    end
    if w.matches((U8(3), (U8(3), "y"))) then
      out.exit(case_label, 10)
      return
    end
    if w.matches(None) then out.exit(case_label, 11); return end
    out.push(case_label, "ok")

primitive MA07Run
  fun apply(out: _SyncOut) =>
    let case_label = "match-on-viewpoint-of-union-constraint"
    out.push(case_label, MA07M(MA07C))
    out.push(case_label, MA07M(MA07D))
    out.push(case_label, MA07M(MA07PC))
    out.push(case_label, MA07M(MA07TC))

class MA07A
  var n: U8 = 1

interface box MA07J
  fun box g_ma07[
    U: (U8 | MA07A ref | None)](u: this->U): (this->MA07A | None | U8)

class MA07C
  fun box g_ma07[U: (U8 | MA07A ref | None)](u: this->U): this->U => u

class MA07D
  fun box g_ma07[U: (U8 | MA07A ref | None)](u: this->U)
    : (this->MA07A | None | U8) =>
    None

interface box MA07P
  fun box p_ma07[U: (U8 | MA07A ref | None)](u: this->U): String

class MA07PC
  fun box p_ma07[U: (U8 | MA07A ref | None)](u: (this->MA07A | None | U8))
    : String =>
    MA07Show(u)

interface box MA07TT
  fun box t_ma07[U: (U8 | MA07A ref | None)](u: this->U)
    : (((this->MA07A | None | U8), U16) | None)

class MA07TC
  fun box t_ma07[U: (U8 | MA07A ref | None)](u: this->U): (this->U, U16) =>
    (u, 77)

primitive MA07Show
  fun apply(x: (MA07A box | None | U8)): String =>
    match x
    | let a: MA07A box => "A" + a.n.string()
    | None => "None"
    | let u: U8 => u.string()
    end

primitive MA07M
  fun apply(x: Any box): String =>
    match x
    | let j: MA07J box =>
      "J " + MA07Show(j.g_ma07[U8](7)) + " " +
        MA07Show(j.g_ma07[(U8 | None)](8)) + " "
        + MA07Show(j.g_ma07[None](None))
    | let p: MA07P box =>
      "P " + p.p_ma07[U8](7) + " " + p.p_ma07[(U8 | None)](8) + " " +
        p.p_ma07[None](None)
    | let t: MA07TT box =>
      "TT " + tt(t.t_ma07[U8](7)) + tt(t.t_ma07[(None | U8)](7)) +
        tt(t.t_ma07[None](None))
    | let c: MA07C box => "C"
    | let c: MA07PC box => "PC"
    | let c: MA07TC box => "TC"
    else
      "other"
    end

  fun tt(x: (((MA07A box | None | U8), U16) | None)): String =>
    match x
    | (let a: (MA07A box | None | U8), let b: U16) =>
      MA07Show(a) + "," + b.string() + ";"
    | None => "none;"
    end

interface MA08NumberEq
  fun box eq(x: U8): Bool
  fun box one_ma08() => None

interface MA08TextEq
  fun box eq(x: String): Bool
  fun box two_ma08() => None

interface MA08ValNumberEq
  fun val eq(x: U8): Bool
  fun box one_ma08() => None

interface MA08TextOrNoneEq
  fun box eq(x: (String | None)): Bool
  fun box one_ma08() => None

interface MA08TextOrBytesEq
  fun box eq(x: (String | Array[U8] val)): Bool
  fun box two_ma08() => None

interface MA08PairEq
  fun box eq(x: (U8, U8)): Bool
  fun box one_ma08() => None

type MA08NumberAndTextEq is (MA08NumberEq box & MA08TextEq box)

class MA08Counter
  var n: U8 = 0

class MA08Other
  var n: U8 = 0

interface MA08CounterEq
  fun box eq(x: MA08Counter ref): Bool
  fun box one_ma08() => None

interface MA08OtherEq
  fun box eq(x: MA08Other ref): Bool
  fun box two_ma08() => None

class MA08Increment
  new create() => None

  fun box eq(x: (MA08Counter ref | MA08Other ref)): Bool =>
    match x
    | let y: MA08Counter ref => y.n = y.n + 1
    | let y: MA08Other ref => y.n = y.n + 1
    end
    true

  fun box one_ma08() => None
  fun box two_ma08() => None

class MA08Three
  new create() => None

  fun box eq(x: (U8 | String | None | Array[U8] val | (U8, U8))): Bool =>
    match x
    | let y: U8 => y == 3
    | let y: String => y == "three"
    | (let y: U8, let z: U8) => (y + z) == 3
    | None => false
    | let y: Array[U8] val => y.size() == 3
    end

  fun box one_ma08() => None
  fun box two_ma08() => None

class MA08Never
  new create() => None
  fun box eq(x: (U8 | String)): Bool => false

primitive MA08Match
  fun number(p: (MA08NumberEq box & MA08TextEq box), v: U8): Bool =>
    match v
    | p => true
    else
      false
    end

  fun only_text_can_be_called(
    p: (MA08ValNumberEq box & MA08TextEq box),
    v: String)
    : Bool
  =>
    match v
    | p => true
    else
      false
    end

  fun pointers(
    p: (MA08TextOrNoneEq box & MA08TextOrBytesEq box),
    v: String
  ): Bool =>
    match v
    | p => true
    else
      false
    end

  fun pair(p: (MA08PairEq box & MA08TextEq box), v: (U8, U8)): Bool =>
    match v
    | p => true
    else
      false
    end

  fun in_a_tuple(p: (MA08NumberEq box & MA08TextEq box), v: (U8, U8)): Bool =>
    match v
    | (p, 1) => true
    else
      false
    end

  fun in_an_unknown_tuple(
    p: (MA08NumberEq box & MA08TextEq box),
    v: Any val
  ): Bool =>
    match v
    | (p, let y: U8) => true
    else
      false
    end

  fun alias(p: MA08NumberAndTextEq, v: U8): Bool =>
    match v
    | p => true
    else
      false
    end

  fun union(
    p: ((MA08NumberEq box & MA08TextEq box) | MA08Never box),
    v: U8
  ): Bool =>
    match v
    | p => true
    else
      false
    end

  fun either_takes(p: (MA08CounterEq box & MA08OtherEq box),
    v: (MA08Counter ref | MA08Other ref | None)): Bool
  =>
    match v
    | p => true
    else
      false
    end

primitive MA08Run
  fun _label(): String => "match-pattern-on-intersection"

  fun apply(out: _SyncOut) =>
    show(out, "number", MA08Match.number(MA08Three, 3),
      MA08Match.number(MA08Three, 4))
    show(out, "only_text_can_be_called",
      MA08Match.only_text_can_be_called(MA08Three, "three"),
      MA08Match.only_text_can_be_called(MA08Three, "four"))
    show(out, "pointers", MA08Match.pointers(MA08Three, "three"),
      MA08Match.pointers(MA08Three, "four"))
    show(out, "pair", MA08Match.pair(MA08Three, (1, 2)),
      MA08Match.pair(MA08Three, (2, 2)))
    show(out, "in_a_tuple", MA08Match.in_a_tuple(MA08Three, (3, 1)),
      MA08Match.in_a_tuple(MA08Three, (4, 1)))
    show(out, "in_an_unknown_tuple",
      MA08Match.in_an_unknown_tuple(MA08Three, (U8(3), U8(1))),
      MA08Match.in_an_unknown_tuple(MA08Three, (U8(4), U8(1))))
    show(out, "alias", MA08Match.alias(MA08Three, 3),
      MA08Match.alias(MA08Three, 4))
    show(out, "union", MA08Match.union(MA08Three, 3),
      MA08Match.union(MA08Never, 3))

    let counter: MA08Counter ref = MA08Counter
    let other: MA08Other ref = MA08Other
    show(out, "either_takes", MA08Match.either_takes(MA08Increment, counter),
      MA08Match.either_takes(MA08Increment, None))
    show(out, "either_takes", MA08Match.either_takes(MA08Increment, other),
      MA08Match.either_takes(MA08Increment, None))
    out.push(_label(), counter.n.string() + " " + other.n.string())

  fun show(out: _SyncOut, name: String, same: Bool, different: Bool) =>
    out.push(_label(), name + ": " + same.string() +
      " " + different.string())

struct MA09S
  var x: U64 = 7

primitive MA09Run
  fun apply(out: _SyncOut) =>
    let case_label = "match-pointer-in-tuple-member"
    out.push(case_label, pointer(("abc".cpointer(), 1)))
    out.push(case_label, pointer(None))
    out.push(case_label, nullable((NullablePointer[MA09S](MA09S), 1)))
    out.push(case_label, nullable((NullablePointer[MA09S].none(), 1)))
    out.push(case_label, nullable(None))

  fun pointer(x: ((Pointer[U8] tag, U8) | None)): String =>
    match x
    | (let p: Pointer[U8] tag, let n: U8) => "pointer " + p.is_null().string()
    else
      "None"
    end

  fun nullable(x: ((NullablePointer[MA09S] ref, U16) | None)): String =>
    match x
    | (let p: NullablePointer[MA09S] ref, let n: U16) =>
      try "nullable " + p()?.x.string() else "null" end
    else
      "None"
    end

primitive MA10P[A: Any val]
  fun eq(that: MA10P[A]): Bool iftype A <: U8 => false
  fun eq(that: MA10P[A]): Bool => this is that
  fun ne(that: MA10P[A]): Bool => not eq(that)

primitive MA10Same[A: Any val]
  fun eq(that: MA10Same[A]): Bool iftype A <: U8 => this is that
  fun eq(that: MA10Same[A]): Bool => this is that
  fun ne(that: MA10Same[A]): Bool => not eq(that)

primitive MA10Shadow[A: Any val]
  fun eq(that: MA10Shadow[A]): Bool iftype A <: U8 => this is that
  fun eq(that: MA10Shadow[A]): Bool => false
  fun ne(that: MA10Shadow[A]): Bool => not eq(that)

trait val MA10ComparesThis[A: Any val]
  fun eq(that: Any val): Bool iftype A <: U8 => this is that
  fun eq(that: Any val): Bool => this is that
  fun ne(that: Any val): Bool => not eq(that)

primitive MA10Provided[A: Any val] is MA10ComparesThis[A]

class val MA10Q
  let s: String
  new val create(s': String) => s = s'

class MA10Main
  let _label: String = "match-primitive-with-specialized-eq"
  let _out: _SyncOut

  new create(out: _SyncOut) =>
    _out = out
    known(MA10Q("known"))
    known(MA10P[U8])
    generic[U16](MA10P[U16])
    generic[U8](MA10Q("generic"))
    generic[U8](MA10P[U8])
    _out.push(_label, not_selected(MA10P[U16]))
    _out.push(_label, not_selected(None))
    _out.push(_label, always_selected(MA10Shadow[U8]))
    _out.push(_label, always_selected(None))
    _out.push(_label, all_same[U8](MA10Same[U8]))
    _out.push(_label, all_same[U16](MA10Same[U16]))
    _out.push(_label, all_same[U16](None))
    _out.push(_label, all_provided[U8](MA10Provided[U8]))
    _out.push(_label, all_provided[U16](None))
    _out.push(_label, "end")

  fun ref not_selected(x: (MA10P[U16] | None)): String =>
    match \exhaustive\ x
    | MA10P[U16] => "P"
    | None => "none"
    end

  fun ref always_selected(x: (MA10Shadow[U8] | None)): String =>
    match \exhaustive\ x
    | MA10Shadow[U8] => "shadow"
    | None => "none"
    end

  fun ref all_same[A: Any val](x: (MA10Same[A] | None)): String =>
    match \exhaustive\ x
    | MA10Same[A] => "same"
    | None => "none"
    end

  fun ref all_provided[A: Any val](x: (MA10Provided[A] | None)): String =>
    match \exhaustive\ x
    | MA10Provided[A] => "provided"
    | None => "none"
    end

  fun ref known(x: (MA10P[U8] | MA10Q)) =>
    match x
    | MA10P[U8] => _out.push(_label, "P")
    | let q: MA10Q => _out.push(_label, q.s)
    end

  fun ref generic[A: Any val](x: (MA10P[A] | MA10Q)) =>
    match x
    | MA10P[A] => _out.push(_label, "P")
    | let q: MA10Q => _out.push(_label, q.s)
    end

primitive MA10Run
  fun apply(out: _SyncOut) =>
    MA10Main(out)

primitive _MA11Side
  fun apply(out: _SyncOut) =>
    out.push("match-sequence-pattern-dynamic", "side: called")

primitive MA11Run
  fun apply(env: Env, out: _SyncOut) =>
    let case_label = "match-sequence-pattern-dynamic"
    let u: (U32 | None) = U32(1)
    match u
    | (out.push(case_label, "union: first element"); U32(1)) =>
      out.push(case_label, "union: matched")
    else
      out.push(case_label, "union: no match")
    end

    let t: ((U32, U32) | String) = (U32(1), U32(2))
    match t
    | ((out.push(case_label, "nested: first element"); U32(1)), U32(2)) =>
      out.push(case_label, "nested: matched")
    else
      out.push(case_label, "nested: no match")
    end

    match t
    | (out.push(case_label, "element: first element"); U32(1), U32(2)) =>
      out.push(case_label, "element: matched")
    else
      out.push(case_label, "element: no match")
    end

    match t
    | (U32(1); U32(99), U32(2)) =>
      out.push(case_label, "last element: matched")
    else
      out.push(case_label, "last element: no match")
    end

    match t
    | (let y: U32 = 7; out.push(case_label, "let: " + y.string()); U32(1),
      U32(2)) =>
      None
    else
      out.push(case_label, "let: no match")
    end

    let a: Any val = U32(1)
    let b: ((Any val, U32) | None) = (a, U32(2))
    match b
    | (out.push(case_label, "boxed: first element"); U32(1), U32(2)) =>
      out.push(case_label, "boxed: matched")
    else
      out.push(case_label, "boxed: no match")
    end

    match b
    | (let z: USize = env.args.size() + 40
      out.push(case_label, "boxed let: " + z.string()); U32(1), U32(2)) =>
      None
    else
      out.push(case_label, "boxed let: no match")
    end

    let n: (U32 | None) = None
    match n
    | (out.push(case_label, "other type: first element"); U32(1)) =>
      out.push(case_label, "other type: matched")
    else
      out.push(case_label, "other type: no match")
    end

    match t
    | (out.push(case_label, "order: first"); U32(1),
      (out.push(case_label, "order: second"); U32(2))) =>
      out.push(case_label, "order: matched")
    else
      out.push(case_label, "order: no match")
    end

    match t
    | (U32(5), (out.push(case_label, "stop: second element"); U32(2))) =>
      out.push(case_label, "stop: matched")
    else
      out.push(case_label, "stop: no match")
    end

    match t
    | (_MA11Side(out); U32(1), U32(2)) => out.push(case_label, "side: matched")
    else
      out.push(case_label, "side: no match")
    end

    match \exhaustive\ n
    | let x: U32 => out.push(case_label, "none: U32")
    | (out.push(case_label, "none: first element"); None) =>
      out.push(case_label, "none: matched")
    end

class MA12Foo
  var n: U64

  new create(n': U64) =>
    n = n'

class MA12Bar
  var m: U64

  new create(m': U64) =>
    m = m'

struct MA12PairStruct
  var s: U64

  new create(s': U64) =>
    s = s'

class \nosupertype\ MA12NoSup
  let v: U64

  new val create(v': U64) =>
    v = v'

primitive MA12CastAliasedTP[T: Any #any]
  fun apply(x: (T! | MA12NoSup val)): T! ? =>
    x as T!

primitive MA12MatchAnyTuple
  fun eq(that: Any val): Bool =>
    match that
    | (let u: U8, let b: Bool) => (u == 7) and b
    else
      false
    end

class MA12Main
  let _label: String = "match-tuple-as-empty-interface"
  let _out: _SyncOut

  new create(out: _SyncOut) =>
    _out = out
    _direct_exhaustive((U8(7), true))
    _direct_value_pattern((U8(7), true))
    _direct_value_pattern((U8(8), true))
    _nested_element(((U8(3), false), "ok"))
    _union_with_nosup((U8(5), true))
    _union_with_nosup(MA12NoSup(9))
    _cast_union_with_nosup((U8(6), false))
    _cast_union_with_nosup(MA12NoSup(10))
    _nosup_ref_tuple_in_union((MA12Foo(1), MA12NoSup(2)))
    _nosup_ref_tuple_in_union(F32(2.5))
    _struct_ref_tuple_in_union((MA12Foo(1), MA12PairStruct(2)))
    _struct_ref_tuple_in_union(F32(3.5))
    _cast_aliased_any_iso((MA12Foo(4), true))
    _cast_aliased_tp(recover iso MA12Foo(5) end)
    _cast_any_iso_to_tuple(
      recover iso
        let pair: Any ref = (MA12Foo(6), MA12Bar(7))
        pair
      end)

  fun ref _direct_exhaustive(t: (U8, Bool)) =>
    let a: Any val =
      match \exhaustive\ t
      | let x: Any val => x
      end
    match a
    | (let u: U8, let b: Bool) =>
      _out.push(_label, "direct:" + u.string() + ":" + b.string())
    else
      _out.push(_label, "direct:else")
    end

  fun ref _direct_value_pattern(t: (U8, Bool)) =>
    match t
    | MA12MatchAnyTuple => _out.push(_label, "valpat:matched")
    else
      _out.push(_label, "valpat:else")
    end

  fun ref _nested_element(t: ((U8, Bool), String)) =>
    match \exhaustive\ t
    | (let a: Any val, let s: String) =>
      match a
      | (let u: U8, let b: Bool) =>
        _out.push(_label, "nested:" + u.string() + ":" + b.string() + ":" + s)
      else
        _out.push(_label, "nested:inner-else")
      end
    end

  fun ref _union_with_nosup(x: ((U8, Bool) | MA12NoSup val)) =>
    match x
    | let a: Any val =>
      match a
      | (let u: U8, let b: Bool) =>
        _out.push(_label, "union:" + u.string() + ":" + b.string())
      else
        _out.push(_label, "union:inner-else")
      end
    | let n: MA12NoSup val =>
      _out.push(_label, "union:nosup:" + n.v.string())
    end

  fun ref _cast_union_with_nosup(x: ((U8, Bool) | MA12NoSup val)) =>
    try
      let a: Any val = x as Any val
      match a
      | (let u: U8, let b: Bool) =>
        _out.push(_label, "cast:" + u.string() + ":" + b.string())
      else
        _out.push(_label, "cast:inner-else")
      end
    else
      _out.push(_label, "cast:error")
    end

  fun ref _nosup_ref_tuple_in_union(x: ((MA12Foo ref, MA12NoSup val) | F32)) =>
    match x
    | let a: Any val =>
      match a
      | let f: F32 => _out.push(_label, "nosupref:f32:" + f.string())
      else
        _out.push(_label, "nosupref:other")
      end
    else
      _out.push(_label, "nosupref:else")
    end

  fun ref _struct_ref_tuple_in_union(x: ((MA12Foo ref,
    MA12PairStruct ref) | F32)) =>
    match x
    | let a: Any val =>
      match a
      | let f: F32 => _out.push(_label, "structref:f32:" + f.string())
      else
        _out.push(_label, "structref:other")
      end
    else
      _out.push(_label, "structref:else")
    end

  fun ref _cast_aliased_any_iso(x: ((MA12Foo ref, Bool) | MA12NoSup val)) =>
    try
      let a: Any tag = x as Any iso!
      _out.push(_label, "as_aliased_iso:ok")
    else
      _out.push(_label, "as_aliased_iso:error")
    end

  fun ref _cast_aliased_tp(f: MA12Foo iso) =>
    let u: (MA12Foo iso! | MA12NoSup val) = f
    try
      let t: MA12Foo tag = MA12CastAliasedTP[MA12Foo iso](u)?
      _out.push(_label, "as_aliased_tp:ok")
    else
      _out.push(_label, "as_aliased_tp:error")
    end

  fun ref _cast_any_iso_to_tuple(x: Any iso) =>
    try
      (let f: MA12Foo iso, let b: MA12Bar tag) =
        (consume x) as (MA12Foo iso^, MA12Bar tag)
      _out.push(_label, "as_iso_tuple:" + f.n.string())
    else
      _out.push(_label, "as_iso_tuple:error")
    end

primitive MA12Run
  fun apply(out: _SyncOut) =>
    MA12Main(out)

primitive MA13Run
  fun apply(out: _SyncOut) =>
    let case_label = "match-tuple-pattern-from-any"
    let a: Any val = (U32(1), "x", (None, U8(2)))
    match a
    | (let x: U32, let s: String, (None, let y: U8)) =>
      out.push(case_label, x.string() + " " + s + " " + y.string())
    else
      out.push(case_label, "no match")
    end

interface val MA14I
  fun f_ma14(): U32

class val MA14One is MA14I
  new val create() => None
  fun f_ma14(): U32 => 1

class val MA14Two is MA14I
  new val create() => None
  fun f_ma14(): U32 => 2

class val MA14Three is MA14I
  new val create() => None
  fun f_ma14(): U32 => 3

type MA14OneOrTwo is ((MA14One, U32) | (MA14Two, U32))
type MA14OneOrNone is ((MA14One, U32) | None)
type MA14InPlace[A: Any val, B: Any val] is (A | B)

primitive MA14Match
  fun show(p: MA14OneOrTwo): String =>
    match p
    | (let c: MA14One, let n: U32) => "One " + n.string()
    | (let c: MA14Two, let n: U32) => "Two " + n.string()
    end

  fun in_place[A: Any val, B: Any val](t: (A | B)): String =>
    match t
    | let p: MA14OneOrTwo => show(p)
    | (let i: MA14I, let n: U32) =>
      "other " + i.f_ma14().string() + "," + n.string()
    else
      "else"
    end

  fun exhaustive[A: Any val, B: Any val](t: (A | B | MA14OneOrTwo)): String =>
    match \exhaustive\ t
    | let p: MA14OneOrTwo => show(p)
    | let b: B => "b"
    | let a: A => "a"
    end

  fun cast[A: Any val, B: Any val](t: (A | B)): String =>
    try show(t as MA14OneOrTwo) else "error" end

  fun any(x: Any val): String =>
    let first = match x | let p: MA14OneOrTwo => show(p) else "else" end
    let second = match x | let p: MA14OneOrNone => "OneOrNone" else "else" end
    first + ", " + second

  fun nested(x: Any val): String =>
    match x
    | (let p: MA14OneOrTwo, let n: U8) => show(p) + " in " + n.string()
    else
      "else"
    end

primitive MA14Run
  fun apply(out: _SyncOut) =>
    let case_label = "match-union-of-tuples-element-by-element"
    out.push(case_label,
      MA14Match.in_place[(MA14One, U32), (MA14I, U32)]((MA14One, 10)))
    out.push(case_label,
      MA14Match.in_place[(MA14One, U32), (MA14I, U32)]((MA14Two, 20)))
    out.push(case_label,
      MA14Match.in_place[(MA14One, U32), (MA14I, U32)]((MA14Three, 30)))
    out.push(case_label,
      MA14Match.exhaustive[(MA14One, U32), (MA14I, U32)]((MA14Two, 40)))
    out.push(case_label,
      MA14Match.exhaustive[(MA14One, U32), (MA14I, U32)]((MA14Three, 50)))
    out.push(case_label,
      MA14Match.cast[(MA14One, U32), (MA14I, U32)]((MA14Two, 60)))
    out.push(case_label,
      MA14Match.cast[(MA14One, U32), (MA14I, U32)]((MA14Three, 70)))

    let t: MA14InPlace[(MA14One, U32), (MA14I, U32)] = (MA14One, 80)
    out.push(case_label, MA14Match.any(t))
    let u: (MA14InPlace[(MA14One, U32), (MA14I, U32)] | None) = t
    out.push(case_label, MA14Match.any(u))
    let plain: (MA14I, U32) = (MA14Two, 90)
    out.push(case_label, MA14Match.any(plain))
    out.push(case_label, MA14Match.nested((t, U8(1))))
    out.push(case_label, MA14Match.nested((plain, U8(2))))

trait val MA15TakesSame[T]
  fun eq(that: T): Bool

class MA15C
  let s: String ref = String

primitive MA15K is MA15TakesSame[MA15K]
  fun eq(that: (MA15K | MA15C ref)): Bool =>
    match that
    | let c: MA15C ref => c.s.append("changed"); true
    else
      true
    end

class val MA15V is MA15TakesSame[MA15V]
  let n: U8
  new val create(n': U8) => n = n'
  fun eq(that: (MA15V | MA15C ref)): Bool =>
    match that
    | let c: MA15C ref => c.s.append("changed"); true
    | let v: MA15V => v.n == n
    end

trait val MA15TakesU8
  fun eq(that: U8): Bool
primitive MA15Five is MA15TakesU8
  fun eq(that: (U8 | MA15C ref)): Bool =>
    match that
    | let c: MA15C ref => c.s.append("changed"); true
    | let n: U8 => n == 5
    end

interface val MA15ReturnsBool
  fun ma15(): None
  fun eq(that: U16): Bool
interface val MA15ReturnsT[T: Any val]
  fun ma15(): None
  fun eq(that: U16): T
primitive MA15Six
  fun ma15(): None => None
  fun eq(that: U16): Bool => that == 6
class val MA15Seven
  fun ma15(): None => None
  fun eq(that: (U16 | None), other: U16 = 7): Bool =>
    match that | let n: U16 => n == other else false end

primitive MA15P
  fun alone[T: MA15TakesSame[T] val](x: (T | MA15C val), t: T): String =>
    match x
    | t => "eq"
    else
      "else"
    end

  fun in_tuple[T: MA15TakesSame[T] val](
    x: ((T | MA15C val), U8),
    t: T
  ): String =>
    match x
    | (t, 1) => "eq"
    else
      "else"
    end

  fun behind_any[T: MA15TakesSame[T] val](x: Any val, t: T): String =>
    match x
    | (t, U8(1)) => "eq"
    else
      "else"
    end

  fun number[T: MA15TakesU8 val](x: (U8 | MA15C val), t: T): String =>
    match x
    | t => "eq"
    else
      "else"
    end

  fun one_bool[T: Any val](
    x: U16,
    p: (MA15ReturnsBool & MA15ReturnsT[T])
  ): String =>
    match x
    | p => "eq"
    else
      "else"
    end

  fun one_bool_in_union[T: Any val](x: U16,
    p: (MA15Six | (MA15ReturnsT[T] & MA15ReturnsBool)))
    : String
  =>
    match x
    | p => "eq"
    else
      "else"
    end

primitive MA15Run
  fun apply(out: _SyncOut) =>
    let case_label = "match-value-pattern-tests-checked-eq-type"
    let c: MA15C val = recover MA15C end
    out.push(case_label, MA15P.alone[MA15K](c, MA15K))
    out.push(case_label, MA15P.alone[MA15K](MA15K, MA15K))
    out.push(case_label, MA15P.alone[MA15V](c, MA15V(1)))
    out.push(case_label, MA15P.alone[MA15V](MA15V(1), MA15V(1)))
    out.push(case_label, MA15P.alone[MA15V](MA15V(2), MA15V(1)))
    out.push(case_label, MA15P.in_tuple[MA15K]((c, 1), MA15K))
    out.push(case_label, MA15P.in_tuple[MA15K]((MA15K, 1), MA15K))
    out.push(case_label, MA15P.in_tuple[MA15K]((MA15K, 2), MA15K))
    out.push(case_label, MA15P.behind_any[MA15V]((c, U8(1)), MA15V(1)))
    out.push(case_label, MA15P.behind_any[MA15V]((MA15V(1), U8(1)), MA15V(1)))
    out.push(case_label, MA15P.number[MA15Five](c, MA15Five))
    out.push(case_label, MA15P.number[MA15Five](5, MA15Five))
    out.push(case_label, MA15P.number[MA15Five](6, MA15Five))
    out.push(case_label, "c.s: \"" + c.s + "\"")
    out.push(case_label, MA15P.one_bool[Bool](6, MA15Six))
    out.push(case_label, MA15P.one_bool[Bool](7, MA15Six))
    out.push(case_label, MA15P.one_bool[Bool](6, MA15Seven))
    out.push(case_label, MA15P.one_bool[Bool](7, MA15Seven))
    out.push(case_label, MA15P.one_bool[Any val](6, MA15Six))
    out.push(case_label, MA15P.one_bool[Any val](7, MA15Six))
    out.push(case_label, MA15P.one_bool[Any val](6, MA15Seven))
    out.push(case_label, MA15P.one_bool[Any val](7, MA15Seven))
    out.push(case_label, MA15P.one_bool_in_union[Bool](6, MA15Six))
    out.push(case_label, MA15P.one_bool_in_union[Bool](7, MA15Six))
    out.push(case_label, MA15P.one_bool_in_union[Bool](6, MA15Seven))
    out.push(case_label, MA15P.one_bool_in_union[Bool](7, MA15Seven))
    out.push(case_label, MA15P.one_bool_in_union[Any val](6, MA15Six))
    out.push(case_label, MA15P.one_bool_in_union[Any val](7, MA15Six))
    out.push(case_label, MA15P.one_bool_in_union[Any val](6, MA15Seven))
    out.push(case_label, MA15P.one_bool_in_union[Any val](7, MA15Seven))
