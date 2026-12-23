use @pony_exitcode[None](code: I32)
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

// Two and Three are one type, and so are G[Two] and G[Three]. The type checker
// can't compare them, because it stops after a number of nested levels, but it
// can compare One with each, so a G[Three] can become a G[Two] through that.
// _any holds a G[Three] ref, which the type checker doesn't treat as its G[Two]
// tag member. Main's trace has to keep the String in it alive. Main garbage
// collects and allocates between reads; if the String were freed, Main would
// read other data in its place. Main declares _early first, so that reach finds
// G[Three] before G[Two].

class val A
class val Box[T]

type One is (A | Box[One])
type Two is (A | Box[(A | Box[Two])])
type Three is (A | Box[(A | Box[(A | Box[Three])])])

class G[T]
  var s: String ref = String

actor Main
  var _early: ((G[Three] tag | Any ref) | None) = None
  var _any: (G[Two] tag | Any ref)
  let _one: G[One] = G[One]

  new create(env: Env) =>
    let g: G[Three] ref = G[Three]
    g.s.append("text")
    _any = g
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
    match _any
    | let g: G[Three] ref => good = g.s == "text"
    end

    if not good then
      @pony_exitcode(2)
    elseif n == 0 then
      @pony_exitcode(1)
    else
      next(n - 1)
    end
