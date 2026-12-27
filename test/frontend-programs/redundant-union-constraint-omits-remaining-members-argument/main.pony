use @pony_exitcode[None](code: I32)

// C val is an I val, so D's constraint has a redundant member. A call on an A
// can omit the argument that I, the member that is left, has a default for. The
// object is a C, so C's own default argument runs. A call of the lambda of a
// partial application can omit the argument too.

interface val I
  fun f(a: I32 = 1): I32

class val C is I
  new val create() => None
  fun f(a: I32 = 2): I32 => a

class D[A: (C val | I val)]
  fun call_it(x: A): I32 => x.f()
  fun partially(x: A): I32 => let p = x~f(); p()

actor Main
  new create(env: Env) =>
    if (D[C].call_it(C) == 2) and (D[I].call_it(C) == 2) and
      (D[C].partially(C) == 2) and (D[I].partially(C) == 2)
    then
      @pony_exitcode(1)
    end
