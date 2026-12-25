use @pony_exitcode[None](code: I32)

// An interface isn't a subtype of a trait that it provides, so a C isn't a T.
trait T
interface I is T
class C is I
class D is T

actor Main
  new create(env: Env) =>
    if (not is_t(D)) or is_t(recover val C end) then
      @pony_exitcode(1)
    end

  fun is_t(x: (C val | D ref)): Bool =>
    match x
    | let t: T ref => true
    else
      false
    end
