// An unconstrained type parameter admits any type, so with A = C the pattern's
// type argument (A & Empty) is (C & Empty), which the operand's C satisfies.
interface Empty

class C

class Box[T]

actor Main
  new create(env: Env) =>
    test[C](Box[C], env)

  fun test[A](b: Box[C], env: Env) =>
    match b
    | let x: Box[(A & Empty)] => env.out.print("matched")
    else
      env.out.print("no match")
    end
