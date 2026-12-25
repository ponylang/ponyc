// In a trait's default method, an iftype in a lambda is an operand of `+`, and
// one in an object literal that is an actor is a field initialiser. Expects
// "x: U8", "x: other" and "field: U8".
trait T
  fun operand[A: Any val](a: A): String =>
    let l = {(): String => "x: " + (iftype A <: U8 then "U8" else "other" end)}
    l()

  fun field[A: Any val](a: A, out: OutStream) =>
    object
      let name: String = iftype A <: U8 then "U8" else "other" end
      be print() => out.print("field: " + name)
    end.print()

class C is T
  new create() => None

actor Main
  new create(env: Env) =>
    env.out.print(C.operand[U8](1))
    env.out.print(C.operand[String]("s"))
    C.field[U8](1, env.out)
