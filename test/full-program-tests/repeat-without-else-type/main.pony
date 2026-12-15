// A repeat loop without an else clause, where no continue or break without a
// value can run the else None the compiler writes for it, has its body's
// type. A break with a value still gives the loop that value.
trait T
  fun f(): U32 =>
    repeat U32(3) until true end

class C is T

primitive G
  fun g[A: Any val](a: A): A =>
    repeat a until true end

primitive P
  fun f(): U32 =>
    repeat U32(1) until true end

  fun g(c: Bool): U32 =>
    repeat
      if c then break U32(2) end
      U32(5)
    until true end

actor Main
  new create(env: Env) =>
    let result: String val =
      P.f().string() + P.g(true).string() + P.g(false).string() +
        C.f().string() + G.g[U32](4).string()

    if result == "12534" then
      env.exitcode(1)
    else
      env.err.print(result)
    end
