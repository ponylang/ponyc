// G is used with types that ponyc can't compare (Two and Three below), so the
// program takes the fallback in tracing. Each type holds a C that code can read
// in one tuple member, and a C tag in another. The elements beside the C tell
// which member a value has. Tracing has to follow the fields of each C that
// code can read.

class G[A]

class val C
  let s: String
  new val create(i: USize) => s = Text(i)
  new ref local(i: USize) => s = Text(i)

struct val S
  let s: String
  new val create(i: USize) => s = Text(i)

class val X
class val Y

primitive Text
  fun apply(i: USize): String =>
    recover String.>append("made at ").>append(i.string()) end

type Issue is (((U8 | None), C val) | (U8, C tag) | None)
type One is ((None, C val) | (U8, C tag) | None)
type AbstractSib is ((Any val, C val) | (U8, C tag) | None)
type IfaceSib is ((Stringable val, C val) | (U8, C tag) | None)
type Nested is ((((U8 | None), C val), Bool) | ((U8, C tag), Bool) | None)
type NestedIn is ((((U8 | None), C val) | (U8, C tag)), Bool)
type OuterSib is (((U8 | None), (C val, Bool)) | (U8, (C tag, Bool)) | None)
type TwoSib is
  (((U8 | None), (U8 | None), C val) | (U8, None, C tag) | (None, U8, C tag) | None)
type AnyElem is (((U8 | None), Any val) | (U8, Any tag) | None)
type UnionElem is (((U8 | None), (C val | String)) | (U8, (C tag | String)) | None)
type Ref is (((U8 | None), C ref) | (U8, C tag) | None)
type Box is (((U8 | None), C box) | (U8, C tag) | None)
type ClassSib is (((X val | Y val), C val) | (X val, C tag) | None)
type StructShape is (((U8 | None), S val) | (U8, S tag) | None)

interface Check
  fun ref print(out: OutStream)

class Values[T]
  let _name: String
  let _good: {(T!, USize): Bool} val
  let _values: Array[T] = _values.create()

  new create(name: String, make: {(USize): T^} val,
    good: {(T!, USize): Bool} val)
  =>
    _name = name
    _good = good
    var i: USize = 0
    while i < 100 do
      _values.push(make(i))
      i = i + 1
    end

  fun ref print(out: OutStream) =>
    var good: USize = 0
    for i in _values.keys() do
      try if _good(_values(i)?, i) then good = good + 1 end end
    end
    out.print(_name + ": " + good.string())

actor Main
  let _out: OutStream
  let _checks: Array[Check]

  new create(env: Env) =>
    _out = env.out
    G[Two]
    G[Mid]
    G[Three]
    _checks = [
      Values[Issue]("a number or None beside the C", {(i) => (None, C(i)) },
        {(t, i) =>
          match t | (None, let c: C val) => c.s == Text(i) else false end })
      Values[One]("None beside the C", {(i) => (None, C(i)) },
        {(t, i) =>
          match t | (None, let c: C val) => c.s == Text(i) else false end })
      Values[AbstractSib]("Any beside the C", {(i) => ("s", C(i)) },
        {(t, i) =>
          match t | (let _: String, let c: C val) => c.s == Text(i) else false end })
      Values[IfaceSib]("an interface beside the C", {(i) => (U16(3), C(i)) },
        {(t, i) =>
          match t | (let _: U16, let c: C val) => c.s == Text(i) else false end })
      Values[Nested]("the tuples are in another tuple", {(i) => ((None, C(i)), true) },
        {(t, i) =>
          match t | ((None, let c: C val), _) => c.s == Text(i) else false end })
      Values[NestedIn]("a union of tuples in a tuple", {(i) => ((None, C(i)), true) },
        {(t, i) =>
          match t | ((None, let c: C val), _) => c.s == Text(i) else false end })
      Values[OuterSib]("the element beside a nested tuple tells", {(i) => (None, (C(i), true)) },
        {(t, i) =>
          match t | (None, (let c: C val, _)) => c.s == Text(i) else false end })
      Values[TwoSib]("two elements beside the C", {(i) => (None, None, C(i)) },
        {(t, i) =>
          match t | (None, None, let c: C val) => c.s == Text(i) else false end })
      Values[AnyElem]("the C is held as Any", {(i) => (None, C(i)) },
        {(t, i) =>
          match t | (None, let c: C val) => c.s == Text(i) else false end })
      Values[UnionElem]("the C is held in a union", {(i) => (None, C(i)) },
        {(t, i) =>
          match t | (None, let c: C val) => c.s == Text(i) else false end })
      Values[Ref]("a C ref", {(i) => (None, C.local(i)) },
        {(t, i) =>
          match t | (None, let c: C box) => c.s == Text(i) else false end })
      Values[Box]("a C box", {(i) => (None, C(i)) },
        {(t, i) =>
          match t | (None, let c: C box) => c.s == Text(i) else false end })
      Values[ClassSib]("classes beside the C", {(i) => (Y, C(i)) },
        {(t, i) =>
          match t | (let _: Y val, let c: C val) => c.s == Text(i) else false end })
      Values[StructShape]("a struct", {(i) => (None, S(i)) },
        {(t, i) =>
          match t | (None, let c: S val) => c.s == Text(i) else false end })
    ]
    churn(20)

  be churn(n: USize) =>
    let junk = Array[String]
    var i: USize = 0
    while i < 20000 do
      junk.push(recover String.>append("junk in ").>append(i.string()) end)
      i = i + 1
    end
    if n > 0 then
      churn(n - 1)
    else
      for check in _checks.values() do check.print(_out) end
    end

// The types below have guard() because TwoGuard has an iftype guard. Without
// it, ponyc can compare all of them, and this program no longer tests types
// that ponyc can't compare.
interface TwoGuard
  fun guarded[TG: Any val](): (U8 | None)
  fun guarded[TG: Any val](): U8 iftype TG <: U8

// Two and Three are one type, but comparing them takes ponyc too many steps. It
// can compare each with Mid. A generic type with all three as its type argument
// makes the program take the fallback in tracing (takes_fallback in
// gentrace.c).
interface Mid
  fun turn(): Mid
  fun swap(): Mid
  fun guard(): TwoGuard

interface R5[V0, V1, V2, V3, V4]
  fun turn(): R5[V1, V2, V3, V4, V0]
  fun swap(): R5[V1, V0, V2, V3, V4]
  fun guard(): TwoGuard

interface R3[V0, V1, V2]
  fun turn(): R3[V1, V2, V0]
  fun swap(): R3[V1, V0, V2]
  fun guard(): TwoGuard

type Two is R5[U8, U16, U32, U64, U128]
type Three is R3[U8, U16, U32]
