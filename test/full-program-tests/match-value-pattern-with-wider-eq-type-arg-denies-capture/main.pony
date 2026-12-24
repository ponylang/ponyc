// The eq of Loose takes more values than a Loose. The case could safely take a
// U8, which the first case leaves, so it can't be left out.
class C
class Loose
  fun eq(that: (Any box | U8)): Bool => true

primitive P
  fun f[A](x: ((A | U8), Bool)): String =>
    match x
    | (let a: C tag, true) => "tag"
    | (Loose, true) => "loose"
    else
      "else"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f[D tag]((U8(1), true)))

class D
