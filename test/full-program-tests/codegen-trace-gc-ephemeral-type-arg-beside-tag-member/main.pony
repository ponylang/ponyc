use @pony_exitcode[None](code: I32)
use @pony_get_exitcode[I32]()
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

// G[String iso] and G[String iso^] are one type at run time. Each field holds a
// ref object of the one type beside a tag member of the other, so a test of the
// object against the tag member succeeds too. The trace has to keep the
// Watched alive all the same. If garbage collection frees a Watched while Main
// runs, its finaliser changes the exit code.

class Watched
  fun _final() =>
    if @pony_get_exitcode() == 0 then
      @pony_exitcode(2)
    end

class G[A]
  let watched: Watched = Watched

actor Main
  var _a: (G[String iso^] tag | G[String iso] ref)
  var _b: (G[String iso] tag | G[String iso^] ref)

  new create(env: Env) =>
    _a = G[String iso]
    _b = G[String iso^]
    next(100)

  be next(n: USize) =>
    @pony_triggergc(@pony_ctx())

    if n > 0 then
      next(n - 1)
    elseif @pony_get_exitcode() == 0 then
      @pony_exitcode(1)
    end
