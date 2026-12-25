// A \noalloc\ method can match a value as a union of tuples. The match copies
// the value to a box only if the program has a tuple type that can match one of
// those tuples and isn't a subtype of the union. This program has another tuple
// type, but it can't match.

type Pair is ((U64, Bool) | (String, Bool))

primitive AsPair
  fun \noalloc\ apply(t: Any val): (Pair | None) =>
    match t
    | let p: Pair => p
    end

actor Main
  new create(env: Env) =>
    let other: (U8, Bool) = (7, true)
    let pair: Pair = (U64(8), true)
    for x in [as Any val: other; pair].values() do
      match AsPair(x)
      | (let n: U64, _) => env.out.print(n.string())
      else
        env.out.print("else")
      end
    end
