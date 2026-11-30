// A generic trait's literal has a match with an unreachable case, and G[A],
// declared before the trait, provides it. The literal is checked once, in T,
// so the test expects the error once, at the literal, with no note for G.
class G[A: Any val] is T[A]
  new create() => None
trait T[A: Any val]
  fun m(x: (A | None)): T[A] ref =>
    object ref is T[A]
      fun k(y: U8): String =>
        match y
        | let u: U8 => "u"
        | let v: U8 => "v"
        end
    end
  fun k(y: U8): String => "t"
actor Main
  new create(env: Env) =>
    env.out.print(G[U8].m(None).k(1))
