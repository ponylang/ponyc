// The type argument makes the operand a union of two tuples whose structs
// differ only in a ^. The compiler doesn't tell the two apart in a match yet
// (ponylang/ponyc#8005).
class C

struct S[A: #any*]
  var x: U64 = 7

primitive P
  fun f[A](x: ((S[C iso^] ref, U8) | A)): String =>
    match x
    | (let s: S[C iso^] ref, let n: U8) => "S " + s.x.string()
    else
      "else"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f[(S[C iso] tag, U8)]((S[C iso^], 1)))
