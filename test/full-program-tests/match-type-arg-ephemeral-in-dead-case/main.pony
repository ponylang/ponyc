// A can be an iso^, which a pattern can't have, so the last pattern has the
// type A!. No value that reaches that case has the type. In all, the earlier
// cases take every value. In rest, only a None reaches the case.
class C

primitive P
  fun all[A: #any*](make: {(): (A^ | None)} val): String =>
    match \exhaustive\ make()
    | let c: C tag => "C"
    | let n: None => "none"
    | let a: A! => "A"
    end

  fun rest[A: #any*](make: {(): (A^ | None)} val): String =>
    match make()
    | let c: C tag => "C"
    | let a: A! => "A"
    else
      "else"
    end

actor Main
  new create(env: Env) =>
    let some = {(): (C iso^ | None) => recover iso C end }
    let none = {(): (C iso^ | None) => None }
    env.out.print(P.all[C iso^](some))
    env.out.print(P.all[C iso^](none))
    env.out.print(P.rest[C iso^](some))
    env.out.print(P.rest[C iso^](none))
