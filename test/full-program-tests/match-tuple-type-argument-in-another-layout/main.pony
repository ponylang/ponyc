// A type argument gives a tuple of unions, which is stored in place. A pattern
// matches if it has the types that the elements have at run time, and gets the
// tuple in its own layout.

type Pair is (U64, Bool)
type Named is (String, Bool)
type Deep is ((U64, Bool), U8)

class Eq
  fun eq(that: (U64, Bool)): Bool => that._1 == 7

primitive P
  fun capture[A: Any val](x: A): String =>
    match x
    | let p: Pair => "pair " + p._1.string() + " " + p._2.string()
    | let p: Named => "named " + p._1 + " " + p._2.string()
    | let p: Deep => "deep " + p._1._1.string() + " " + p._2.string()
    else "else"
    end

  fun value[A: Any val](x: A, e: Eq): String =>
    match x
    | e => "eq"
    else "else"
    end

  fun inner[A: Any val](x: (U8, A)): String =>
    match x
    | (let a: U8, let p: Pair) => a.string() + " " + p._1.string()
    else "else"
    end

actor Main
  new create(env: Env) =>
    let o = env.out
    o.print(P.capture[((U64 | None), Bool)]((U64(7), true)))
    o.print(P.capture[((U64 | None), Bool)]((None, true)))
    o.print(P.capture[((U64 | String), Bool)](("a", false)))
    o.print(P.capture[(((U64 | None), Bool), (U8 | None))](((8, true), U8(9))))
    o.print(P.capture[(((U64 | None), Bool), (U8 | None))](((8, true), None)))
    o.print(P.capture[(U64, Bool)]((10, true)))
    o.print(P.value[((U64 | None), Bool)]((U64(7), true), Eq))
    o.print(P.value[((U64 | None), Bool)]((U64(8), true), Eq))
    o.print(P.value[((U64 | None), Bool)]((None, true), Eq))
    o.print(P.inner[((U64 | None), Bool)]((1, (U64(2), true))))
    o.print(P.inner[((U64 | None), Bool)]((1, (None, true))))
