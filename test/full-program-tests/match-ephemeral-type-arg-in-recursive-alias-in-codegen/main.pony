// Rec refers to itself, so the compiler can't check every form of a Rec[X iso]
// with and without a ^. The capabilities fit, so the error comes only when the
// compiler generates the match.
class X
class Many[A: #any*]
type Rec[A: #any*] is (A | Many[Rec[A]])
trait T[A: #any*]

class K is T[Rec[X iso^]]

primitive P
  fun apply(x: (T[Rec[X iso]] ref | K ref)): String =>
    match x
    | let k: K ref => "K"
    else
      "else"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P(K))
