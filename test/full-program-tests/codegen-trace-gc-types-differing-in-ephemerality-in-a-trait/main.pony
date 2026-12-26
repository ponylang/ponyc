// C[String iso] and C[String iso^] are different types, and the program uses
// C[String iso] first. Only C[String iso^] is a U[String iso^]. The trace of a
// field with that trait in its type has to find it, or a garbage collection
// frees what the object references.

use @pony_exitcode[None](code: I32)
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

trait T

trait U[A: #any*]
  fun text(): String box

class C[A: #any*] is U[A]
  var s: String ref = String
  fun text(): String box => s

class First
  var c: (C[String iso] tag | None) = None

actor Main
  let _first: First = First
  let _alone: Array[U[String iso^] box] = _alone.create()
  let _in_union: Array[(T tag | U[String iso^] box)] = _in_union.create()

  new create(env: Env) =>
    var i: USize = 0

    while i < 100 do
      _alone.push(make(i))
      _in_union.push(make(i))
      i = i + 1
    end

    next(3)

  fun make(i: USize): C[String iso^] ref =>
    let c: C[String iso^] ref = C[String iso^]
    c.s.>append("text ").append(i.string())
    c

  be next(n: USize) =>
    @pony_triggergc(@pony_ctx())

    if n > 0 then next(n - 1) else done() end

  be done() =>
    // This reuses the memory of what was freed.
    let other = Array[String ref]
    var i: USize = 0

    while i < 2000 do
      other.push(String.>append("another text"))
      i = i + 1
    end

    // The exit code has one bit for each kind of field that is wrong.
    var wrong: I32 = 0

    for (j, c) in _alone.pairs() do
      if not is_text(c, j) then wrong = wrong or 1 end
    end

    for (j, c) in _in_union.pairs() do
      match c
      | let c': C[String iso^] box =>
        if not is_text(c', j) then wrong = wrong or 2 end
      else
        wrong = wrong or 2
      end
    end

    @pony_exitcode(wrong)

  fun is_text(c: U[String iso^] box, i: USize): Bool =>
    c.text() == ("text " + i.string())
