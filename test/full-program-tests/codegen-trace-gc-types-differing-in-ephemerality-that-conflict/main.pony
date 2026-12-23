// Each array can hold two types that are one type at run time, one as a tag and
// one as a box. A trace can't tell them apart. The type that the program uses
// first decides, and here that's a T1[X iso, X iso] or T2[X iso, X iso], as the
// first C1 or C2 is. So the trace has to find what the objects reference.

use @pony_exitcode[None](code: I32)
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

class X

trait T1[A, B]
trait T2[A, B]

class C1[A, B] is T1[A, B]
  let s: String
  new create(i: USize) => s = Text(i)

class C2[A, B] is T2[A, B]
  let s: String
  new create(i: USize) => s = Text(i)

primitive Text
  fun apply(i: USize): String =>
    recover String .> append("text ") .> append(i.string()) end

// Reach finds these types before any other below.
class First
  var c1: (C1[X iso, X iso] | None) = None
  var t1: (T1[X iso, X iso] | None) = None
  var c2: (C2[X iso, X iso] | None) = None
  var t2: (T2[X iso, X iso] | None) = None

actor Main
  let _first: First = First

  // The first C1 is the tag.
  let _array1: Array[(C1[X iso, X iso] tag | T1[X iso^, X iso] box)] =
    _array1.create()

  // This can't hold the first C2.
  let _array2: Array[(C2[X iso^, X iso] tag | T2[X iso^, X iso^] box)] =
    _array2.create()

  new create(env: Env) =>
    var i: USize = 0

    while i < 100 do
      _array1.push(C1[X iso^, X iso](i))
      _array2.push(C2[X iso^, X iso^](i))
      i = i + 1
    end

    next(3)

  be next(n: USize) =>
    @pony_triggergc(@pony_ctx())

    if n > 0 then next(n - 1) else done() end

  be done() =>
    // This reuses the memory of what was freed.
    let other = Array[String]
    var i: USize = 0

    while i < 4000 do
      other.push(recover String .> append("another text") end)
      i = i + 1
    end

    // The exit code has one bit for each array that is wrong.
    var wrong: I32 = 0

    for (j, h) in _array1.pairs() do
      match h
      | let c: C1[X iso^, X iso] box =>
        if c.s != Text(j) then wrong = wrong or 1 end
      else
        wrong = wrong or 1
      end
    end

    for (j, h) in _array2.pairs() do
      match h
      | let c: C2[X iso^, X iso^] box =>
        if c.s != Text(j) then wrong = wrong or 2 end
      else
        wrong = wrong or 2
      end
    end

    @pony_exitcode(wrong)
