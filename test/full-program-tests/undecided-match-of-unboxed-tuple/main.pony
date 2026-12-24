// Whether J[U8] is a subtype of I[U8] has no answer, because the type arguments
// grow each time that their methods are compared. C lists both. A tuple that
// isn't boxed has no type descriptor to test, so F can't find out whether `t`
// matches.
interface J[A]
  fun next(): J[Array[A]]

interface I[A]
  fun next(): I[Array[A]]

class C[A] is (J[A] & I[A])
  fun next(): C[Array[A]] => C[Array[A]]

primitive F
  fun apply[T: Any val, P: Any val](t: T): String =>
    match t
    | let x: P => "yes"
    else "no" end

actor Main
  new create(env: Env) =>
    let c: C[U8] val = recover C[U8] end
    env.out.print(F[(J[U8] val, U8), (I[U8] val, U8)]((c, U8(1))))
