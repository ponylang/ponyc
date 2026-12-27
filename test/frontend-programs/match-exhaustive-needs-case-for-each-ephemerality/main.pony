// A G[C iso^] isn't a G[C iso], so a match on both types needs a case for each.
class C
class G[A: #any*]

actor Main
  new create(env: Env) =>
    let x: (G[C iso] | G[C iso^]) = G[C iso^]

    match \exhaustive\ x
    | let _: G[C iso] => env.out.print("iso")
    end

    match \exhaustive\ x
    | let _: G[C iso] => env.out.print("iso")
    | let _: G[C iso^] => env.out.print("iso^")
    end
