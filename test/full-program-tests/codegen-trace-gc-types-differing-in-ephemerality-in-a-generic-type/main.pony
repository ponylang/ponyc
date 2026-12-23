// Holder[X iso] and Holder[X iso^] are one type at run time, and the program
// uses Holder[X iso] first. So the trace of its field is built for a
// U[X iso] box. Every C in the program is a C[X iso^], which isn't one. The
// trace still has to find what it references.

use @pony_exitcode[None](code: I32)
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

class X

trait T

trait U[A]
  fun text(): String box

class C[A] is U[A]
  let s: String
  new create(i: USize) => s = Text(i)
  fun text(): String box => s

primitive Text
  fun apply(i: USize): String =>
    recover String .> append("text ") .> append(i.string()) end

class Holder[A]
  let c: (T tag | U[A] box)
  new create(c': (T tag | U[A] box)) => c = c'

actor Keeper[A]
  let _kept: Array[(T tag | U[A] val)] = _kept.create()

  be keep(c: (T tag | U[A] val)) => _kept.push(c)
  be collect() => @pony_triggergc(@pony_ctx())

  be check(main: Main, is_c: {((T tag | U[A] val), USize): Bool} val) =>
    var ok = _kept.size() == 100

    for (i, c) in _kept.pairs() do
      if not is_c(c, i) then ok = false end
    end

    main.kept(ok)

// Reach finds these types before any other below.
class First
  var h: (Holder[X iso] | None) = None
  var a: (Array[(T tag | U[X iso] box)] | None) = None
  var k: (Keeper[X iso] | None) = None

actor Main
  let _first: First = First
  let _holders: Array[Holder[X iso^]] = _holders.create()
  let _array: Array[(T tag | U[X iso^] box)] = _array.create()
  let _keeper: Keeper[X iso^] = Keeper[X iso^]

  // The exit code has one bit for each kind of holder that is wrong.
  var _wrong: I32 = 0

  new create(env: Env) =>
    var i: USize = 0

    while i < 100 do
      _holders.push(Holder[X iso^](C[X iso^](i)))
      _array.push(C[X iso^](i))
      _keeper.keep(recover C[X iso^](i) end)
      i = i + 1
    end

    next(3)

  be next(n: USize) =>
    @pony_triggergc(@pony_ctx())
    _keeper.collect()

    if n > 0 then next(n - 1) else done() end

  be done() =>
    // This reuses the memory of what was freed.
    let other = Array[String]
    var i: USize = 0

    while i < 4000 do
      other.push(recover String .> append("another text") end)
      i = i + 1
    end

    for (j, h) in _holders.pairs() do
      if not is_c(h.c, j) then _wrong = _wrong or 1 end
    end

    for (j, c) in _array.pairs() do
      if not is_c(c, j) then _wrong = _wrong or 2 end
    end

    _keeper.check(this, {(c: (T tag | U[X iso^] val), i: USize): Bool =>
      match c
      | let c': C[X iso^] val => c'.s == Text(i)
      else
        false
      end
    })

  be kept(ok: Bool) =>
    if not ok then _wrong = _wrong or 4 end
    @pony_exitcode(_wrong)

  fun is_c(c: (T tag | U[X iso^] box), i: USize): Bool =>
    match c
    | let c': C[X iso^] box => c'.s == Text(i)
    else
      false
    end
