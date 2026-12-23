use @pony_exitcode[None](code: I32)
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

// Three and Four are one type, and so are G[Three] and G[Four]. The compiler
// can't compare them, because it stops after a number of nested levels, but it
// can compare One with each, so a G[Four] can become a G[Three] through that.
// _held holds a G[Four] ref as a G[Three] ref. Main's trace has to keep the
// String in it alive. Main garbage collects and allocates between reads; if the
// String were freed, Main would read other data in its place. Main declares
// _early first, so that reach finds G[Four] before G[Three].

class val A
class val Box[T]

type One is (A | Box[One])
type Three is (A | Box[(A | Box[(A | Box[Three])])])
type Four is (A | Box[(A | Box[(A | Box[(A | Box[Four])])])])

class G[T]
  var s: String ref = String

actor Main
  var _early: (G[Four] ref | None) = None
  var _held: (G[Three] ref | None)
  let _one: G[One] = G[One]

  new create(env: Env) =>
    let g: G[Four] ref = G[Four]
    g.s.append("text")
    let one: G[One] ref = g
    _held = one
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
    | let g: G[Four] ref => good = g.s == "text"
    end

    if not good then
      @pony_exitcode(2)
    elseif n == 0 then
      @pony_exitcode(1)
    else
      next(n - 1)
    end
