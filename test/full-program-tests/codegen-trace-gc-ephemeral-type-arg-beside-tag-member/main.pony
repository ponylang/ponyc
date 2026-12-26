use @pony_exitcode[None](code: I32)
use @pony_get_exitcode[I32]()
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

// G[String iso] and G[String iso^] are different types. _a and _b each hold a
// ref object of the one type beside a tag member of the other. The tag member
// can't hold the object, so the trace has to follow the object's fields, as in
// _c. The finaliser of each Watched sets a bit, so the output says which ones
// were freed before the program ended. That's none, and the exit code is 7
// because the last finalisers run when the program ends.

class Watched
  let _code: I32

  new create(code: I32) =>
    _code = code

  fun _final() =>
    @pony_exitcode(@pony_get_exitcode() or _code)

class G[A: #any*]
  let watched: Watched
  new create(code: I32) => watched = Watched(code)

class Other

actor Main
  let _env: Env
  var _a: (G[String iso^] tag | G[String iso] ref)
  var _b: (G[String iso] tag | G[String iso^] ref)
  var _c: (Other tag | G[String iso^] ref)

  new create(env: Env) =>
    _env = env
    _a = G[String iso](1)
    _b = G[String iso^](2)
    _c = G[String iso^](4)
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
