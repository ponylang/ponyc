// With U8 for both B and C, (B & C) is an intersection of U8 with itself,
// which must be the plain U8. The program must compile and print isect.
primitive P
  fun isect[B: Any val, C: Any val](x: (B & C)): String =>
    match x
    | let z: B => "isect"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.isect[U8, U8](1))
