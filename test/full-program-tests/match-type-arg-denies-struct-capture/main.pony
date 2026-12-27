// The type argument makes the operand a union of two tuples whose structs
// differ only in their capability.
struct S
  var x: U64 = 7

primitive P
  fun f[A](x: ((S ref, U8) | A)): String =>
    match x
    | (let s: S ref, let n: U8) => "S " + s.x.string()
    else
      "else"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f[(S tag, U8)]((S, 1)))
