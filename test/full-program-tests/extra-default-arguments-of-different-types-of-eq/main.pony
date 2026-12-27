// The members' second parameters have different types, and the match has no
// argument for them.
class val X
  let n: U8
  new val create(n': U8) => n = n'

interface val Eq1
  fun eq(that: X box): Bool

class val A
  new val create() => None
  fun eq(that: X box, y: String = "a"): Bool => that.n == 1

class val B
  new val create() => None
  fun eq(that: X box, y: U32 = 1): Bool => that.n == 2

primitive G
  fun m[T: Eq1 val](p: T, x: X): Bool =>
    match x
    | p => true
    else false
    end

actor Main
  new create(env: Env) =>
    let u: (A | B) = A
    env.out.print(G.m[(A | B)](u, X(1)).string())
