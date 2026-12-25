// With 9 iso types in type arguments, the compiler can't check every form of
// the types with and without a ^. The capabilities fit, so the error comes only
// when the compiler generates the match.
class X
trait T[A, B, C, D, E, F, G, H, I]

class K is
  T[X iso^, X iso^, X iso^, X iso^, X iso^, X iso^, X iso^, X iso^, X iso^]

primitive P
  fun apply(x: (T[X iso, X iso, X iso, X iso, X iso, X iso, X iso, X iso,
    X iso] ref | K ref)): String
  =>
    match x
    | let k: K ref => "K"
    else
      "else"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P(K))
