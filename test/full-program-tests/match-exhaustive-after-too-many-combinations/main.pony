// To find what these cases leave needs more work than MAX_MATCH_WORK in
// src/libponyc/expr/match.c. The match is exhaustive and must still compile.
type N is (U8 | U16)

primitive P
  fun f[A: Any val, B: Any val, C: Any val](
    x: ((A | B), (A | B), C, C, C, C, C, C, C, C, C, C, C, C, C, C, C, C, C, C,
      C, C)): String
  =>
    match \exhaustive\ x
    | (let y: A, let z: A, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _,
      _, _) => "AA"
    | (let y: A, let z: B, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _,
      _, _) => "AB"
    | (let y: B, let z: A, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _,
      _, _) => "BA"
    | (_, _, let a: U8, let b: U8, let c: U8, let d: U8, _, _, _, _, _, _, _, _,
      _, _, _, _, _, _, _, _) => "0"
    | (_, _, _, _, _, _, let a: U8, let b: U8, let c: U8, let d: U8, _, _, _, _,
      _, _, _, _, _, _, _, _) => "1"
    | (_, _, _, _, _, _, _, _, _, _, let a: U8, let b: U8, let c: U8, let d: U8,
      _, _, _, _, _, _, _, _) => "2"
    | (_, _, _, _, _, _, _, _, _, _, _, _, _, _, let a: U8, let b: U8,
      let c: U8, let d: U8, _, _, _, _) => "3"
    | (_, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, let a: U8,
      let b: U8, let c: U8, let d: U8) => "4"
    | (let y: B, let z: B, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _,
      _, _) => "BB"
    end

actor Main
  new create(env: Env) =>
    let n: U16 = 1
    env.out.print(P.f[String, Bool, N]((true, "s", n, n, n, n, n, n, n, n, n, n,
      n, n, n, n, n, n, n, n, n, n)))
    env.out.print(P.f[String, Bool, N]((true, true, n, n, n, n, n, n, n, n, n,
      n, n, n, n, n, n, n, n, n, n, n)))
