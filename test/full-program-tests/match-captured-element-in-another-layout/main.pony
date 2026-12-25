// An element of the matched tuple is a tuple with another layout than each
// tuple in the pattern's union: it has a pointer where they have a number. The
// capture gets it as the tuple that it matches, so an assignment to a wider
// tuple reads the right elements. The element is in a box, or in place.

type Pair is ((U8, String) | (U16, String))
type Named is (Pair, String)

primitive F
  fun wide(t: ((U8 | U16), String)): String =>
    let first = match t._1
      | let a: U8 => a.string()
      | let b: U16 => "wide " + b.string()
      end
    first + "," + t._2

  fun apply(x: Any val): String =>
    match x
    | let t: Named => wide(t._1) + " " + t._2
    else "else"
    end

actor Main
  new create(env: Env) =>
    let small: ((U8 | U16 | None), String) = (U8(6), "seven")
    let large: ((U8 | U16 | None), String) = (U16(300), "four")
    let none: ((U8 | U16 | None), String) = (None, "eight")
    for v in [as ((U8 | U16 | None), String): small; large; none].values() do
      let boxed: Any val = v
      env.out.print(F((boxed, "five")))
      env.out.print(F((v, "six")))
    end
