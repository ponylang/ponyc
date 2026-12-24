// Each of the first 11 cases tests two elements that no other case tests. To
// find what they leave is more work than the compiler does for one match, and
// the error for the unsafe case says so.
class X
class G[A]
type N is (U8 | U16)

primitive P
  fun f[A](
    x: ((G[X] ref | A), N, N, N, N, N, N, N, N, N, N, N, N, N, N, N, N, N, N,
      N, N, N, N)): String
  =>
    match x
    | (_, let a: U8, let b: U8, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _,
      _, _, _, _, _) => "0"
    | (_, _, _, let a: U8, let b: U8, _, _, _, _, _, _, _, _, _, _, _, _, _,
      _, _, _, _, _) => "1"
    | (_, _, _, _, _, let a: U8, let b: U8, _, _, _, _, _, _, _, _, _, _, _,
      _, _, _, _, _) => "2"
    | (_, _, _, _, _, _, _, let a: U8, let b: U8, _, _, _, _, _, _, _, _, _,
      _, _, _, _, _) => "3"
    | (_, _, _, _, _, _, _, _, _, let a: U8, let b: U8, _, _, _, _, _, _, _,
      _, _, _, _, _) => "4"
    | (_, _, _, _, _, _, _, _, _, _, _, let a: U8, let b: U8, _, _, _, _, _,
      _, _, _, _, _) => "5"
    | (_, _, _, _, _, _, _, _, _, _, _, _, _, let a: U8, let b: U8, _, _, _,
      _, _, _, _, _) => "6"
    | (_, _, _, _, _, _, _, _, _, _, _, _, _, _, _, let a: U8, let b: U8, _,
      _, _, _, _, _) => "7"
    | (_, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, let a: U8,
      let b: U8, _, _, _, _) => "8"
    | (_, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, let a: U8,
      let b: U8, _, _) => "9"
    | (_, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _,
      let a: U8, let b: U8) => "10"
    | (let g: G[X] ref, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _,
      _, _, _, _) => "G"
    else
      "else"
    end

actor Main
  new create(env: Env) =>
    let n: U16 = 1
    env.out.print(P.f[G[X] val](
      (G[X], n, n, n, n, n, n, n, n, n, n, n, n, n, n, n, n, n, n, n, n, n, n)))
