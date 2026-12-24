// With A as U32, Box[(Bar[A] & Empty)] is Box[(Bar[U32] & Empty)], which is
// the operand's type. With X as U8, A can be Wrap[U8], so Box[A] can be a
// Box[Wrap[U8]].
interface Empty
trait Bar[T]
class Box[T]
class Wrap[X]

primitive P
  fun f[A](b: Box[Bar[U32]]): String =>
    match b
    | let x: Box[(Bar[A] & Empty)] => "matched"
    else
      "no match"
    end

  fun g[X: Any val, A: Wrap[X]](x: (Box[A] | None)): String =>
    match x
    | let y: Box[Wrap[U8]] => "matched"
    else
      "no match"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f[U32](Box[Bar[U32]]))
    env.out.print(P.g[U8, Wrap[U8]](Box[Wrap[U8]]))
