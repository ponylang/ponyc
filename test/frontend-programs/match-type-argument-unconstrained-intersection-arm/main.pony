// An unconstrained type parameter admits any type, so with A = C the pattern's
// type argument (Get[A] & Named) is the operand's (Get[C] & Named).
trait Get[A]
  fun get(): A^

interface Named
  fun name(): String

class C

class Box[T]

actor Main
  new create(env: Env) =>
    test[C](Box[(Get[C] & Named)], env)

  fun test[A](b: Box[(Get[C] & Named)], env: Env) =>
    match b
    | let x: Box[(Get[A] & Named)] => env.out.print("matched")
    else
      env.out.print("no match")
    end
