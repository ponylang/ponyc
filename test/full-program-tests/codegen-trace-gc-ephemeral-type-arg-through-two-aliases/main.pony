use @pony_exitcode[None](code: I32)
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

// G[String iso] and G[String iso^] are one type at run time, but the type
// checker treats them as unrelated types. Here the ^ is behind an alias of an
// alias. Main's trace has to keep each String alive through a G[String iso] tag
// member that can also hold a G[SE2] ref. Main garbage collects and allocates
// between reads; if a String were freed, Main would read other data in its
// place. Main declares _early first, so that reach finds the ^ type before the
// other. Don't add another pair of types that differ only in ^: it would make
// ponyc test the value of every holder against each member, which would hide a
// mistake with this pair.

type SE is String iso^
type SE2 is SE

class G[A]
  var s: String ref = String

primitive Make
  fun apply(text: String): G[SE2] ref =>
    let g: G[SE2] ref = G[SE2]
    g.s = String.>append(text)
    g

actor Main
  var _early: ((G[SE2] tag | Any ref) | None) = None
  var _same: (G[String iso] tag | G[SE2] ref)
  var _any: (G[String iso] tag | Any ref)

  new create(env: Env) =>
    _same = Make("one")
    _any = Make("two")
    next(100)

  be next(n: USize) =>
    @pony_triggergc(@pony_ctx())
    let junk = Array[String ref]
    var i: USize = 0
    while i < 1000 do
      junk.push(String.>append("xxxxx"))
      i = i + 1
    end
    var good = false
    match (_same, _any)
    | (let a: G[SE2] ref, let b: G[SE2] ref) =>
      good = (a.s == "one") and (b.s == "two")
    end
    if not good then @pony_exitcode(2)
    elseif n == 0 then @pony_exitcode(1)
    else next(n - 1) end
