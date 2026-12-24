// Whether J[U8] is a subtype of I[U8] has no answer, because the type arguments
// grow each time that their methods are compared. An object has a type
// descriptor to test, so a match on one works. A match on two unboxed values
// doesn't need the answer if the other value can't match.
interface J[A]
  fun next(): J[Array[A]]

interface I[A]
  fun next(): I[Array[A]]

class C[A] is (J[A] & I[A])
  fun next(): C[Array[A]] => C[Array[A]]

primitive One
  fun apply[T: Any val, P: Any val](t: T): String =>
    match t
    | let x: P => "yes"
    else "no" end

primitive First
  fun apply[T: Any val, P: Any val, S: Any val, Q: Any val](t: T, s: S): String
  =>
    match (t, s)
    | (let x: P, let y: Q) => "yes"
    else "no" end

primitive Second
  fun apply[T: Any val, P: Any val, S: Any val, Q: Any val](t: T, s: S): String
  =>
    match (s, t)
    | (let y: Q, let x: P) => "yes"
    else "no" end

actor Main
  new create(env: Env) =>
    let c: C[U8] val = recover C[U8] end
    env.out.print("object: " + One[J[U8] val, I[U8] val](c))
    env.out.print("undecided part first: " +
      First[(J[U8] val, U8), (I[U8] val, U8), U32, U16]((c, 1), 3))
    env.out.print("undecided part second: " +
      Second[(J[U8] val, U8), (I[U8] val, U8), U32, U16]((c, 1), 3))
