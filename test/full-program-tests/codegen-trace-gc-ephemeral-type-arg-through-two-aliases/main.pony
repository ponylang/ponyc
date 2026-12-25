use @pony_exitcode[None](code: I32)
use @pony_get_exitcode[I32]()
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

// G[String iso] and G[String iso^] are one type at run time. Here the ^ is
// behind an alias of an alias. No match can take a G[SE2] ref out of _same or
// _any, because it can't tell it from a G[String iso] tag. So the trace must
// not follow the object's fields, and garbage collection frees what they hold.
// In _other, the tag member can't hold a G, so the trace has to follow the
// fields.
//
// The finaliser of each Watched sets a bit, so the output says which ones were
// freed: 1 for _same, 2 for _any, 4 for _other. That last finaliser runs when
// the program ends, so the exit code is 4.
//
// Main declares _early first, so that reach finds the ^ type before the other.
// Don't add another pair of types that differ only in ^: the program would take
// the fallback in tracing (takes_fallback in gentrace.c) without this pair,
// which would hide a mistake with it.

type SE is String iso^
type SE2 is SE

class Watched
  let _code: I32

  new create(code: I32) =>
    _code = code

  fun _final() =>
    @pony_exitcode(@pony_get_exitcode() or _code)

class G[A]
  let watched: Watched
  new create(code: I32) => watched = Watched(code)

class Other

actor Main
  let _env: Env
  var _early: ((G[SE2] tag | Any ref) | None) = None
  var _same: (G[String iso] tag | G[SE2] ref)
  var _any: (G[String iso] tag | Any ref)
  var _other: (Other tag | G[SE2] ref)

  new create(env: Env) =>
    _env = env
    _same = G[SE2](1)
    _any = G[SE2](2)
    _other = G[SE2](4)
    next(100)

  be next(n: USize) =>
    @pony_triggergc(@pony_ctx())

    if n > 0 then
      next(n - 1)
    else
      let freed = @pony_get_exitcode()
      @pony_exitcode(0)
      _env.out.print(freed.string())
    end
