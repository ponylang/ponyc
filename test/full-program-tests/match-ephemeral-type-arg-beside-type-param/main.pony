// A K[X iso] isn't a T[X iso^], and a K[(A, X iso)] isn't a T[(A, X iso^)]. The
// two methods compile, because another class could provide both traits. No
// object here reaches the pattern.
class X
trait T[A: #any*]
class K[A] is T[A]

primitive P
  fun f[A](x: (T[A] | None)): String =>
    match x
    | let t: T[X iso^] => "T"
    else
      "else"
    end

  fun g[A](x: (T[(A, X iso)] | None)): String =>
    match x
    | let t: T[(A, X iso^)] => "T"
    else
      "else"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f[X ref](K[X ref]))
    env.out.print(P.f[X iso](K[X iso]))
    env.out.print(P.g[U8](K[(U8, X iso)]))
