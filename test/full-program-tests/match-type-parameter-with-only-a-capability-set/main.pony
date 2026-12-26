// A constraint that is only a capability set says no more about a value's type
// than no constraint does. For some type arguments, a match on such a type
// parameter would take a value with a wrong capability. That case is left out,
// and the `else` runs.
class C

primitive P
  fun named[A: (#alias | C val)](x: (A! | None)): String =>
    match x
    | let c: C => "C"
    | None => "None"
    else
      "else"
    end

  fun set[A: #alias](x: (C val | None)): String =>
    match x
    | let a: A => "A"
    | None => "None"
    else
      "else"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.named[C ref](C))
    env.out.print(P.named[C val](recover C end))
    env.out.print(P.named[C tag](C))
    env.out.print(P.named[U8](1))
    env.out.print(P.set[C val](recover C end))
    env.out.print(P.set[C ref](recover C end))
    env.out.print(P.set[U8](recover C end))
