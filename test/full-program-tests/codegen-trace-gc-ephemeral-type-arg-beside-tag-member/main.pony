use @pony_exitcode[None](code: I32)
use @pony_get_exitcode[I32]()
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

// G[String iso] and G[String iso^] are one type at run time. _a and _b each
// hold a ref object of the one type beside a tag member of the other. No match
// can take the object out as anything but a tag, because the tag member can
// hold another actor's object. So the trace must not follow the object's
// fields, and garbage collection frees what they hold. In _c, the tag member
// can't hold a G, so the trace has to follow the fields. The finaliser of each
// Watched sets a bit, so the output says which ones were freed: 1 for _a, 2 for
// _b, 4 for _c. That last finaliser runs when the program ends, so the exit
// code is 4.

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
