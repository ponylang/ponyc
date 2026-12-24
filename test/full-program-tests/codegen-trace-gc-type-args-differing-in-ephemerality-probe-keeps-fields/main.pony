use @pony_exitcode[None](code: I32)
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

// C[String iso] and C[String iso^] are one type at run time, so this program
// takes the fallback trace of #8005: each holder is traced by testing the
// object against each of its members. The T tag member of _held could hold
// another actor's object, so _held's trace can't read a U box's fields in
// general. A C provides U and not T, so the match check proves that no T is a
// C, and code can match a C box out of _held. The trace finds that with the
// match check and traces a C's fields. Main garbage collects and allocates
// between reads; if the String were freed, Main would read other data in its
// place.

trait T

trait U
  fun text(): String box

class C[A] is U
  var s: String ref = String
  fun text(): String box => s

actor Main
  var _early: (C[String iso] tag | None) = None
  var _held: (T tag | U box)

  new create(env: Env) =>
    let c: C[String iso^] ref = C[String iso^]
    c.s.append("held")
    _held = c
    next(100)

  be next(n: USize) =>
    @pony_triggergc(@pony_ctx())
    let junk = Array[String ref]
    var i: USize = 0
    while i < 1000 do
      junk.push(String.>append("xxxxx"))
      i = i + 1
    end

    let good =
      match _held
      | let c: C[String iso^] box => c.text() == "held"
      else
        false
      end

    if not good then
      @pony_exitcode(2)
    elseif n == 0 then
      @pony_exitcode(1)
    else
      next(n - 1)
    end
