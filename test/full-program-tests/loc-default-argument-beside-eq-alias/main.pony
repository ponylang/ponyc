use eq = "builtin"
use @pony_exitcode[None](code: I32)

// A __loc default argument doesn't clash with a use alias named eq.
actor Main
  new create(env: Env) =>
    if line() == 7 then
      @pony_exitcode(1)
    end

  fun line(loc: SourceLoc = __loc): USize =>
    loc.line()
