// The two types differ only in a ^ on each of 9 iso types. That's more than the
// compiler tries with and without the ^ (ponylang/ponyc#8005). The pair has a
// type parameter, so the compiler settles it when it generates the match, and
// leaves the case out, as in match-ephemeral-type-arg-beside-type-param.
class C
class G[X: #any*, Y]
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
