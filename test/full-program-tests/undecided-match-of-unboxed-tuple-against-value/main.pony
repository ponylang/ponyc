// Whether J[U8] is a subtype of I[U8] has no answer, because the type arguments
// grow each time that their methods are compared. The pattern is a value whose
// eq takes an (I[U8], U8). The match puts the tuple in a box, so it can test the
// type of each element.
interface J[A]
  fun next(): J[Array[A]]

interface I[A]
  fun next(): I[Array[A]]

class C[A] is (J[A] & I[A])
  fun next(): C[Array[A]] => C[Array[A]]

class val Pattern[P: Any val]
  new val create() => None
  fun eq(that: P): Bool => true

primitive F
  fun apply[T: Any val, P: Any val](t: T): String =>
    match t
    | Pattern[P] => "yes"
    else "no" end

actor Main
  new create(env: Env) =>
    let c: C[U8] val = recover C[U8] end
    env.out.print(F[(J[U8] val, U8), (I[U8] val, U8)]((c, U8(1))))
