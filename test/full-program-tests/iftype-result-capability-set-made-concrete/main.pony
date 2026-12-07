// A's capability is the set #read, so outside the branch the then branch's
// value is a Stringable box, the set's concrete upper capability. Expects
// "string x", "stringable 3" and "no".
class Thing
  new create() => None

primitive P
  fun f[A: Any #read](a: A): String =>
    let w = iftype A <: Stringable #read then a else Thing end
    match w
    | let s: String box => "string " + s
    | let s: Stringable box => "stringable " + s.string()
    else
      "no"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f[String box]("x"))
    env.out.print(P.f[U8 val](3))
    env.out.print(P.f[Thing box](Thing))
