// IncA[B] stands for Inc[B] val, which breaks Inc's constraint outside the
// branch, so the iftype's type has Show, which Inc provides, and make[String]
// never builds Inc[String]. Expects "5" and "x".
interface val Bits
  fun popcount(): U8

interface Show
  fun show(): String

class val Inc[B: Bits] is Show
  let _b: B
  new val create(b: B) => _b = b
  fun show(): String => _b.popcount().string()

type IncA[X: Bits] is Inc[X] val

class val Plain[B: Stringable val] is Show
  let _b: B
  new val create(b: B) => _b = b
  fun show(): String => _b.string()

primitive P
  fun make[B: Stringable val](b: B): String =>
    let w =
      iftype B <: U8 then
        let i: IncA[B] = Inc[B](b)
        i
      else
        Plain[B](b)
      end
    w.show()

actor Main
  new create(env: Env) =>
    env.out.print(P.make[U8](31))
    env.out.print(P.make[String]("x"))
