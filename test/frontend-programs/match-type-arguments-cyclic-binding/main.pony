// The pattern needs A = Bar[B] and B = Bar[A], which no finite types satisfy,
// so it can never match.
class Bar[T]
class Foo[P, Q, R]

actor Main
  new create(env: Env) =>
    test[U8, U8](Foo[Bar[U8], Bar[U8], U8], env)

  fun test[A, B](b: Foo[Bar[B], Bar[A], B], env: Env) =>
    match b
    | let x: Foo[A, B, A] => env.out.print("matched")
    else
      env.out.print("no match")
    end
