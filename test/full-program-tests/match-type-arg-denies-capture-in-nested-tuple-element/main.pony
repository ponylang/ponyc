// Each element of the inner tuple can hold a C as a ref and as a val. Some
// values can safely match the pattern, so leaving the case out would miss
// them.
class C

primitive P
  fun f[A](x: (((A | C ref), (A | C ref)), U8)): String =>
    match x
    | ((let a: C ref, let b: C ref), let n: U8) => "matched"
    else
      "else"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f[C val](((C, C), 1)))
