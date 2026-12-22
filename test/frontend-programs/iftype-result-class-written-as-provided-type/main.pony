// Outside the branch, Inc[B] breaks Inc's constraint, so the iftype's type
// has Show, which Inc provides, and make[String] never builds Inc[String].
// Expects "5" and "x".
interface val Bits
  fun popcount(): U8

interface Show
  fun show(): String

class val Inc[B: Bits] is Show
  let _b: B
  new val create(b: B) => _b = b
  fun show(): String => _b.popcount().string()

class val Plain[B: Stringable val] is Show
  let _b: B
  new val create(b: B) => _b = b
  fun show(): String => _b.string()

primitive P
  fun make[B: Stringable val](b: B): Show val =>
    iftype B <: U8 then
      Inc[B](b)
    else
      Plain[B](b)
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.make[U8](31).show())
    env.out.print(P.make[String]("x").show())
