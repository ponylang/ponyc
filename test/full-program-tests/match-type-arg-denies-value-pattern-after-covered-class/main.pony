// A value pattern takes the values that its eq method takes, here a C ref. The
// first case takes every K, but no C, so the second case isn't dead. With A as
// C box, the case isn't safe for each C, and leaving it out would miss a C ref.
// With A as U8, the case is safe.
class C
class K
  fun eq(that: C ref): Bool => true

primitive P
  fun f[A](x: (A | C ref | K box), k: K): String =>
    match x
    | let t: K box => "K"
    | k => "equal"
    else
      "else"
    end

  fun in_tuple[A](x: ((A | C ref | K box), U8), k: K): String =>
    match x
    | (let t: K box, let n: U8) => "K"
    | (k, 1) => "equal"
    else
      "else"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f[U8](C, K))
    env.out.print(P.in_tuple[U8]((C, 1), K))
    env.out.print(P.f[C box](C, K))
    env.out.print(P.in_tuple[C box]((C, 1), K))
