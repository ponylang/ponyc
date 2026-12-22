use @pony_exitcode[None](code: I32)

// C val is an I val, so D's constraint has a redundant member. Calls on an A
// use the default arguments of I, the member that is left.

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
    if (D[C].call_it(C) == 1) and (D[I].call_it(C) == 1) and
      (D[I].partially(C) == 1)
    then
      @pony_exitcode(1)
    end
