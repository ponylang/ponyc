use @pony_exitcode[None](code: I32)
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

// One, Two and Three are one type, written with different numbers of levels,
// and so are the three Gs. _held holds a G[Three] ref as a G[Two] ref, and
// Main's trace has to keep the String in it alive. Main garbage collects and
// allocates between reads; if the String were freed, Main would read other data
// in its place. Main declares _early first, so that reach finds G[Three] before
// G[Two].

class val A
class val Box[T]

type One is (A | Box[One])
type Two is (A | Box[(A | Box[Two])])
type Three is (A | Box[(A | Box[(A | Box[Three])])])

class G[T]
  var s: String ref = String

actor Main
  var _early: (G[Three] ref | None) = None
  var _held: (G[Two] ref | None)
  let _one: G[One] = G[One]

  new create(env: Env) =>
    let g: G[Three] ref = G[Three]
    g.s.append("text")
    _held = g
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
    match _held
    | let g: G[Three] ref => good = g.s == "text"
    end

    if not good then
      @pony_exitcode(2)
    elseif n == 0 then
      @pony_exitcode(1)
    else
      next(n - 1)
    end
