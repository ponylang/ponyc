// A union of one machine word is stored as the word, but each member still has
// its own capability. The case is safe for a U8 box and not for a U8 tag, and at
// run time they are the same type.
type OrBox[A] is (A | U8 box)

primitive P
  fun f[A](x: (A | String)): Bool =>
    match x
    | let n: U8 box => true
    else
      false
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f[OrBox[U8 tag]](U8(5)).string())
