// f() is checked once, in T, where the None case can be reached. C is
// T[(U8 | None)], so for C the A case already matches None. The \exhaustive\
// match is not an error; expects 1.
trait T[A: Any val]
  fun f(x: (A | None)): U8 =>
    match \exhaustive\ x
    | let a: A => 1
    | None => 0
    end
class C is T[(U8 | None)]
  new create() => None
actor Main
  new create(env: Env) => env.out.print(C.f(None).string())
