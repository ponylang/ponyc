use @pony_exitcode[None](code: I32)

// A partial application on an intersection runs the default argument of the
// class, not that of a member. That has to stay so when an alias repeats in the
// intersection, also for a type that a viewpoint makes. Each default argument
// gives a different number.

trait M1
  fun q(a: I32 = 3): I32

trait M2
  fun q(a: String): I32

trait M3
  fun q(a: (I32 | None) = 2): I32

type Inner is (M2 & M3)
type Outer is (M1 & Inner & Inner)

class C is (M1 & M2 & M3)
  fun q(a: (I32 | None | String) = None): I32 =>
    match a
    | let n: I32 => n
    else 1 end

class F
  let _o: Outer = C

  fun field(): I32 => _o~q()()
  fun view(x: box->Outer): I32 => x~q()()
  fun direct(x: Outer): I32 => x~q()()

actor Main
  new create(env: Env) =>
    // Three partial applications that each give 1.
    let r = (F.field() * 100) + (F.view(C) * 10) + F.direct(C)
    @pony_exitcode(r)
