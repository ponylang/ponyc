// With U8 for both B and C, (B | C) is a union of U8 with itself, which must
// be the plain U8. Matching a local of type (B | C) and iterating an
// Array[(B | C)] must both compile and run, and print B and 121.
primitive P
  fun matched[B: Any val, C: Any val](b: B, c: C): String =>
    let x: (B | C) = b
    match x
    | let y: B => "B"
    else "other" end

  fun iterated[B: Stringable val, C: Stringable val](b: B, c: C): String =>
    let out = recover trn String end
    let xs: Array[(B | C)] = [b; c; b]
    for x in xs.values() do
      out.append(x.string())
    end
    consume out

actor Main
  new create(env: Env) =>
    env.out.print(P.matched[U8, U8](1, 2))
    env.out.print(P.iterated[U8, U8](1, 2))
