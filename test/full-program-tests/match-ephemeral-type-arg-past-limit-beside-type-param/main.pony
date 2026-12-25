// With 9 iso types in one type argument, the compiler can't check every form of
// the types with and without a ^. The pair has a type parameter, so the error
// comes only when the compiler generates the match.
class C
class G[X, Y]
type Four is (C iso, C iso, C iso, C iso)
type FourEph is (C iso^, C iso^, C iso^, C iso^)

primitive P
  fun apply[A](x: (G[(FourEph, FourEph, C iso^), A] | None)): String =>
    match x
    | let y: G[(Four, Four, C iso), A] => "G"
    else
      "none"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P[U8](G[(FourEph, FourEph, C iso^), U8]))
