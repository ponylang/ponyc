// A can be an iso^, so the second pattern has a part that no pattern can have.
// The first case takes every C, but not the whole pattern type.
class C
class D

primitive P
  fun union[A: #any*, B](make: {(): (A^ | B^)} val): String =>
    match make()
    | let c: C tag => "C"
    | let r: (A | D ref) => "A or D"
    else
      "else"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.union[C iso^, D box]({(): (C iso^ | D box) => D }))
