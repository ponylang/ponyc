// I's f() matches (A | None) with a case for A and one for None. It is checked
// once, in I, where the None case can be reached. C is I[(U8 | None)], so for
// C the A case already matches None. Expects the program to compile and print
// 1, with no error.
interface I[A: Any val]
  fun f(x: (A | None)): U8 =>
    match \exhaustive\ x
    | let a: A => 1
    | None => 0
    end
class C is I[(U8 | None)]
  new create() => None
actor Main
  new create(env: Env) => env.out.print(C.f(None).string())
