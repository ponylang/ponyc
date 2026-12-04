// With X = Bar[U32] and A = U32, Bar[A] provides HasM and equals X, so the
// pattern can match.
interface HasM
  fun m(): U32 ?

class Bar[T]
  fun m(): T ? => error

class Box[T]

actor Main
  new create(env: Env) =>
    test[Bar[U32], U32](Box[Bar[U32]], env)

  fun test[X: HasM, A](b: Box[X], env: Env) =>
    match b
    | let x: Box[Bar[A]] => env.out.print("matched")
    else
      env.out.print("no match")
    end
