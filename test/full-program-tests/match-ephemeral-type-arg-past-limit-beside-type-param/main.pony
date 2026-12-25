// With 9 iso types in one type argument, the compiler doesn't check every form
// of the types with and without a ^. It still finds that the two differ only in
// a ^. The pair has a type parameter, so it finds that when it generates the
// match, and leaves the case out, as in
// match-ephemeral-type-arg-beside-type-param.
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
