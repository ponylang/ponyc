// The pattern needs A = Bar[B] and B = Bar[A]. Only a recursive type, such
// as a recursive alias, satisfies that, so the compiler has no proof that the
// pattern can't match, and the case gets a runtime check. With A and B both
// U8, the value doesn't match.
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
