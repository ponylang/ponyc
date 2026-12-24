// The compiler can't decide whether Two and Three are the same type, so it
// can't decide whether only the ^ keeps the types in f apart. A match on them
// is an error. In control, no type argument has a ^.
class val A
class val Box[T]

type Two is (A | Box[(A | Box[Two])])
type Three is (A | Box[(A | Box[(A | Box[Three])])])

class X
class G[T, U]

primitive P
  fun f(x: (G[Two, X iso] ref | None)): String =>
    match x
    | let g: G[Three, X iso^] ref => "G"
    else
      "else"
    end

  fun control(x: (G[Two, X ref] ref | None)): String =>
    match x
    | let g: G[Three, X ref] ref => "G"
    else
      "else"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f(G[Two, X iso]))
    env.out.print(P.control(G[Two, X ref]))
