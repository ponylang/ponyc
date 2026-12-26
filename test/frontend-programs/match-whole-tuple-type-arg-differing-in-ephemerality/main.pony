// The compiler doesn't tell a G[X iso] from a G[X iso^] in a match, whether the
// pattern takes the tuple's elements or the whole tuple. For the whole tuple,
// this error comes before the one about the tuple's layout.
class X
class G[A: #any*]

type T is (G[X iso^] ref, U8)

actor Main
  new create(env: Env) =>
    env.out.print(parts((G[X iso], 1)))
    env.out.print(whole((G[X iso], 1)))

  fun parts(x: (G[X iso] ref, U8)): String =>
    match x
    | (let g: G[X iso^] ref, let n: U8) => "matched"
    else
      "else"
    end

  fun whole(x: (G[X iso] ref, U8)): String =>
    match x
    | let t: T => "matched"
    else
      "else"
    end
