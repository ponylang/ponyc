// The type argument makes the operand a union of two tuples whose structs
// have one type descriptor, so no test at run time can tell the two apart.
class C

struct S[A]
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
