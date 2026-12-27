// The compiler can't decide whether Two and Three are the same type. In f, the
// type arguments X iso and X iso^ keep the types apart anyway.
class W[A]

interface GrowTwo[A]
  fun f(): GrowTwo[W[A]]

interface GrowThree[A]
  fun f(): GrowThree[W[A]]

type Two is GrowTwo[U8]
type Three is GrowThree[U8]

class X
class G[T, U: #any*]

primitive P
  fun f(x: (G[Two, X iso] ref | None)): String =>
    match x
    | let g: G[Three, X iso^] ref => "G"
    else
      "else"
    end

  fun no_ephemeral(x: (G[Two, X iso] ref | None)): String =>
    match x
    | let g: G[Three, X iso] ref => "G"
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
