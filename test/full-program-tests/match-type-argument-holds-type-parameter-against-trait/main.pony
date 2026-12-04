// With X = Bar[U32] and A = U32, Bar[A] provides Tr[U32] and equals X, so the
// pattern can match.
trait Tr[T]

class Bar[T] is Tr[T]

class Box[T]

actor Main
  new create(env: Env) =>
    test[Bar[U32], U32](Box[Bar[U32]], env)

  fun test[X: Tr[U32], A](b: Box[X], env: Env) =>
    match b
    | let x: Box[Bar[A]] => env.out.print("matched")
    else
      env.out.print("no match")
    end
