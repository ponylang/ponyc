// The type argument decides the capability with which eq takes the primitive.
// With A as C val, that is safe, and the case takes the primitive. With A as
// C ref, it isn't, and the primitive goes to the else or to another case.
class C
class D

primitive K[A: Any #read]
  fun eq(that: A->Any ref): Bool => this is that
  fun ne(that: A->Any ref): Bool => not eq(that)

primitive P
  fun all_cases[A: Any #read](x: (K[A] | D val)): String =>
    match \exhaustive\ x
    | K[A] => "K"
    | let d: D val => "D"
    end

  fun with_else[A: Any #read](x: (K[A] | D val)): String =>
    match x
    | K[A] => "K"
    else
      "else"
    end

  // The first case doesn't take every K[A], because its element of the tuple can
  // be 2.
  fun with_other_case[A: Any #read](x: ((K[A] | D val), U8)): String =>
    match \exhaustive\ x
    | (K[A], 1) => "K, 1"
    | (let k: (K[A] | D val), let n: U8) => "other, " + n.string()
    end

actor Main
  new create(env: Env) =>
    let d = recover val D end
    env.out.print(P.all_cases[C val](K[C val]))
    env.out.print(P.all_cases[C val](d))
    env.out.print(P.with_else[C val](K[C val]))
    env.out.print(P.with_else[C ref](K[C ref]))
    env.out.print(P.with_else[C ref](d))
    env.out.print(P.with_other_case[C val]((K[C val], 1)))
    env.out.print(P.with_other_case[C ref]((K[C ref], 1)))
