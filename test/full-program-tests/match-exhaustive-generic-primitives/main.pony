// The eq of G[U8] takes a G[U8], so the case G[U8] takes every G[U8].
primitive G[A]
primitive H[A]

actor Main
  new create(env: Env) =>
    env.out.print(f(G[U8]))
    env.out.print(f(H[U8]))
    env.out.print(g[U16](G[U16]))

  fun f(x: (G[U8] | H[U8])): String =>
    match \exhaustive\ x
    | G[U8] => "G"
    | H[U8] => "H"
    end

  fun g[A](x: (G[A] | H[A])): String =>
    match \exhaustive\ x
    | G[A] => "G"
    | H[A] => "H"
    end
