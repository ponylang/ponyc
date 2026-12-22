use @pony_exitcode[None](code: I32)

// Each trait's default method is inherited where the narrowed type parameter
// can't become one of the class's own: the class gives one type parameter for
// two of the trait's, or a type that mentions one. The narrowed values must
// have the same representation as other values of the type argument.

class Cell[X: Any val]
  var v: X
  new create(v': X) => v = v'

interface val Made
  new val create()
  fun get(): U8

trait val B

class val Wrap[T: Any val] is B
  new val create() => None
  fun get(): U8 => 1

trait Construct[X: Made]
  fun construct(): U8 =>
    iftype X <: B then X.create().get() else 0 end

class ConstructWrap[T: Any val] is Construct[Wrap[T]]
  new create() => None

trait Narrow[X: Any val, Y: Any val]
  fun through_cell(p: X): X =>
    iftype X <: Stringable val then Cell[X](p).v else p end

  fun read_cell(c: Cell[X] box): X =>
    iftype X <: Stringable val then c.v else c.v end

  fun local(p: X): X =>
    iftype X <: Any val then
      let y: X = Cell[X](p).v
      y
    else
      p
    end

  fun call(p: X): String =>
    iftype X <: Stringable val then p.string() else "no" end

  fun add(p: X): U64 =>
    iftype X <: U64 then (p + Cell[X](p).v) + (p * 2) else 0 end

  fun both(p: X, q: Y): U64 =>
    iftype X <: Stringable val then
      iftype Y <: U64 then
        let same = (digestof Cell[X](p).v) == (digestof q)
        Cell[Y](q).v + if same then 1 else 0 end
      else
        0
      end
    else
      0
    end

class NarrowOne[T: Any val] is Narrow[T, T]
  new create() => None

trait Tuple[X: Any val]
  fun tuple(p: X): X =>
    iftype X <: Any val then
      let y: X = Cell[X](p).v
      y
    else
      p
    end

class TupleOf[T: Any val] is Tuple[(T, U64)]
  new create() => None

// The trait's own constraint has a set of capabilities.
trait AnyCap[X: Any #any, Y: Any #any]
  fun same(p: X): Bool =>
    iftype X <: Any val then p is p else false end

  fun same_iso(p: X): Bool =>
    iftype X <: Any iso then p is p else false end

  fun same_alias(p: X): Bool =>
    iftype X! <: Any tag then p is p else false end

  fun same_ephemeral(p: X): Bool =>
    iftype X^ <: Any iso^ then p is p else false end

class AnyCapOne[T: Any #any] is AnyCap[T, T]
  new create() => None

class AnyCapTuple[T: Any val] is AnyCap[(T, U64), U8]
  new create() => None

trait ReadCap[X: Stringable #read, Y: Stringable #read]
  fun call(p: X): String =>
    iftype X <: Stringable val then p.string() else "no" end

class ReadCapOne[T: Stringable #read] is ReadCap[T, T]
  new create() => None

trait ConstructAny[X: Made #any]
  fun construct(): U8 =>
    iftype X <: B then X.create().get() else 0 end

class ConstructAnyWrap[T: Any val] is ConstructAny[Wrap[T]]
  new create() => None

// The type argument is also another member of a union.
trait Repeat[X: Any val, Y: Any val]
  fun number(p: X, first: Bool): (X | U64) =>
    iftype X <: Stringable val then
      if first then p else U64(3) end
    else
      U64(0)
    end

  fun tuple(p: X, first: Bool): Bool =>
    iftype X <: Any val then
      let r = if first then p else (U64(3), "z") end
      Cell[(X | (U64, String))](r).v is r
    else
      false
    end

class RepeatOne[T: Any val] is Repeat[T, T]
  new create() => None

class val Plain
  new val create() => None

actor Main
  new create(env: Env) =>
    let n = NarrowOne[U64]
    let s = NarrowOne[String]
    let t = NarrowOne[(U64, String)]
    (let t1, let t2) = t.local((7, "x"))
    (let u1, let u2) = TupleOf[String].tuple(("x", 7))

    // The exit code is 1, or the number of the first check that fails plus 1.
    let checks = [
      ConstructWrap[U8].construct() == 1
      n.through_cell(7) == 7
      n.read_cell(Cell[U64](7)) == 7
      n.local(7) == 7
      n.call(7) == "7"
      n.add(7) == 28
      n.both(7, 7) == 8
      s.through_cell("x") == "x"
      s.read_cell(Cell[String]("x")) == "x"
      s.call("x") == "x"
      s.add("x") == 0
      NarrowOne[Plain].call(Plain) == "no"
      t1 == 7
      t2 == "x"
      u1 == "x"
      u2 == 7
      AnyCapOne[U64].same(7)
      AnyCapTuple[String].same(("a", 7))
      AnyCapOne[(Cell[U8] iso, Cell[U8] iso)].same_iso(
        (recover Cell[U8](1) end, recover Cell[U8](2) end))
      AnyCapOne[(Cell[U8] iso, Cell[U8] iso)].same_alias(
        (recover Cell[U8](1) end, recover Cell[U8](2) end))
      AnyCapOne[(Cell[U8] iso, Cell[U8] iso)].same_ephemeral(
        (recover Cell[U8](1) end, recover Cell[U8](2) end))
      ReadCapOne[U64].call(7) == "7"
      ConstructAnyWrap[U8].construct() == 1
      RepeatOne[U64].number(7, true) == 7
      RepeatOne[U64].number(7, false) == 3
      RepeatOne[(U64, String)].tuple((7, "q"), true)
      RepeatOne[(U64, String)].tuple((7, "q"), false)
    ]
    var code: I32 = 1
    for (i, ok) in checks.pairs() do
      if not ok then
        code = i.i32() + 2
        break
      end
    end
    @pony_exitcode(code)
