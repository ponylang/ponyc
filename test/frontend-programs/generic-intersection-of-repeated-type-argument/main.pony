// With U8 for both B and C, (Get[B] & Get[C]) is an intersection of Get[U8]
// with itself, which must be the plain Get[U8]. The program must compile and
// print isect.
interface val Get[A: Any val]
  fun get(): A

primitive Seven
  fun get(): U8 => 7

primitive P
  fun isect[B: Any val, C: Any val](x: (Get[B] & Get[C])): String =>
    match x
    | let z: Get[B] => "isect"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.isect[U8, U8](Seven))
