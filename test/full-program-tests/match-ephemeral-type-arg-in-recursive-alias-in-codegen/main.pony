// Rec refers to itself. A Rec[X iso] and a Rec[X iso^] are different types, so
// a K isn't a T[Rec[X iso]].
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
