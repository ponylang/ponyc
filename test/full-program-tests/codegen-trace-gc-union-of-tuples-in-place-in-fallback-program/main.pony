// G is used with types that ponyc can't compare (Two and Three below), so the
// program takes the fallback in tracing. These unions of tuples are stored in
// place, and the None beside a C says that code can read the C, so tracing has
// to follow its fields. The unions are in a field, in an array and in messages.

class G[A]

class C
  let s: String
  new create(i: USize) => s = Text(i)

primitive Text
  fun apply(i: USize): String =>
    recover String.>append("made at ").>append(i.string()) end

primitive Garbage
  fun apply() =>
    let junk = Array[String]
    var i: USize = 0
    while i < 20000 do
      junk.push(recover String.>append("junk in ").>append(i.string()) end)
      i = i + 1
    end

type Ref is (((U8 | None), C ref) | (U8, C tag))
type Val is (((U8 | None), C val) | (U8, C tag))

class Cell
  let ref_in_field: Ref
  new create(i: USize) => ref_in_field = (None, C(i))

actor Keeper
  let _out: OutStream
  let _vals: Array[Val] = _vals.create()

  new create(out: OutStream) => _out = out

  be take(t: Val) => _vals.push(t)

  be churn(n: USize) =>
    Garbage()
    if n > 0 then churn(n - 1) else check() end

  fun check() =>
    var good: USize = 0
    for (i, t) in _vals.pairs() do
      match t
      | (None, let c: C val) => if c.s == Text(i) then good = good + 1 end
      end
    end
    _out.print("sent " + good.string())

actor Main
  let _env: Env
  let _refs: Array[Ref] = _refs.create()
  let _cells: Array[Cell] = _cells.create()

  new create(env: Env) =>
    G[Two]
    G[Mid]
    G[Three]
    _env = env
    var i: USize = 0
    while i < 500 do
      _refs.push((None, C(i)))
      _cells.push(Cell(i))
      i = i + 1
    end
    churn(20)

  be churn(n: USize) =>
    Garbage()
    if n > 0 then churn(n - 1) else check() end

  fun check() =>
    var good: USize = 0
    for (i, t) in _refs.pairs() do
      match t
      | (None, let c: C box) => if c.s == Text(i) then good = good + 1 end
      end
    end
    _env.out.print("array " + good.string())

    good = 0
    for (i, cell) in _cells.pairs() do
      match cell.ref_in_field
      | (None, let c: C box) => if c.s == Text(i) then good = good + 1 end
      end
    end
    _env.out.print("field " + good.string())

    let keeper = Keeper(_env.out)
    var i: USize = 0
    while i < 500 do
      keeper.take((None, recover val C(i) end))
      i = i + 1
    end
    keeper.churn(20)
    collect_sent(20)

  be collect_sent(n: USize) =>
    // Main made the sent objects. Without garbage of its own, it wouldn't
    // collect, and they would stay in memory whatever Keeper traces.
    Garbage()
    if n > 0 then collect_sent(n - 1) end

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
