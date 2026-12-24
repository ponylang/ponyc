use @pony_exitcode[None](code: I32)
use @pony_get_exitcode[I32]()
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

// G[String iso] and G[String iso^] are one type at run time, but the type
// checker treats them as unrelated types. Here the ^ is behind an alias of an
// alias. Main's trace has to keep each Watched alive through a G[String iso]
// tag member that can also hold a G[SE2] ref. If garbage collection frees a
// Watched while Main runs, its finaliser changes the exit code. A match can't
// take a G[SE2] ref out of these fields, because it can't tell it from a
// G[String iso] tag. Main declares _early first, so that reach finds the ^ type
// before the other. Don't add another pair of types that differ only in ^: it
// would make ponyc test the value of every holder against each member, which
// would hide a mistake with this pair.

type SE is String iso^
type SE2 is SE

class Watched
  fun _final() =>
    if @pony_get_exitcode() == 0 then
      @pony_exitcode(2)
    end

class G[A]
  let watched: Watched = Watched

actor Main
  var _early: ((G[SE2] tag | Any ref) | None) = None
  var _same: (G[String iso] tag | G[SE2] ref)
  var _any: (G[String iso] tag | Any ref)

  new create(env: Env) =>
    _same = G[SE2]
    _any = G[SE2]
    next(100)

  be next(n: USize) =>
    @pony_triggergc(@pony_ctx())

    if n > 0 then
      next(n - 1)
    elseif @pony_get_exitcode() == 0 then
      @pony_exitcode(1)
    end
