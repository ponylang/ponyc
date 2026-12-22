// Captured by name or as `j = i`, the Inc[B] value is stored in a field of
// type Show, which Inc provides, so the lambdas' classes are valid for any B.
// Expects "55" and "no".
interface val Bits
  fun popcount(): U8

interface Show
  fun show(): String

class val Inc[B: Bits] is Show
  let _b: B
  new val create(b: B) => _b = b
  fun show(): String => _b.popcount().string()

primitive P
  fun make[B: Stringable val](b: B): String =>
    iftype B <: U8 then
      let i = Inc[B](b)
      let k1 = {()(i): String => i.show()} val
      let k2 = {()(j = i): String => j.show()} val
      k1() + k2()
    else
      "no"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.make[U8](31))
    env.out.print(P.make[String]("x"))
