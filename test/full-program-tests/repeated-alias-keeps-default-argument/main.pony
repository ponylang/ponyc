use @pony_exitcode[None](code: I32)

// Which method a partial application on an intersection uses, and so which
// default argument it passes, depends on how aliases group the members. The
// method of M1 is the one for Outer, because the method of Inner is the one of
// M2. That has to stay so when Inner repeats, also for a type that a viewpoint
// makes.

trait M1
  fun q(a: I32 = 1): I32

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
    else 9 end

class F
  let _o: Outer = C

  fun field(): I32 => _o~q()()
  fun view(x: box->Outer): I32 => x~q()()
  fun direct(x: Outer): I32 => x~q()()

actor Main
  new create(env: Env) =>
    // Three partial applications that each pass 1.
    let r = (F.field() * 100) + (F.view(C) * 10) + F.direct(C)
    @pony_exitcode(r)
