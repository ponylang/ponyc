// Captured by name or as `j = i`, the Inc[B] value is a field of the type
// Inc provides, Show, so the lambdas' classes are valid for any B. Expects
// "55" and "no".
interface Show
  fun show(): String

class val Inc[B: U8 val] is Show
  let _b: B
  new val create(b: B) => _b = b
  fun show(): String => (_b + 1).string()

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
    env.out.print(P.make[U8](4))
    env.out.print(P.make[String]("x"))
