use @pony_exitcode[None](code: I32)
use @pony_get_exitcode[I32]()
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

// G[SE2] is G[String iso^]: the ^ is behind an alias of an alias. No match can
// take a G[SE2] ref out of _same or _any, because it can't tell it from a
// G[String iso^] tag. So the trace must not follow the object's fields, and
// garbage collection frees what they hold. In _other, the tag member is
// G[String iso], which is another type, so the trace has to follow the fields.
//
// The finaliser of each Watched sets a bit, so the output says which ones were
// freed: 1 for _same, 2 for _any, 4 for _other. That last finaliser runs when
// the program ends, so the exit code is 4.

type SE is String iso^
type SE2 is SE

class Watched
  let _code: I32

  new create(code: I32) =>
    _code = code

  fun _final() =>
    @pony_exitcode(@pony_get_exitcode() or _code)

class G[A: #any*]
  let watched: Watched
  new create(code: I32) => watched = Watched(code)

actor Main
  let _env: Env
  var _same: (G[String iso^] tag | G[SE2] ref)
  var _any: (G[String iso^] tag | Any ref)
  var _other: (G[String iso] tag | G[SE2] ref)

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
