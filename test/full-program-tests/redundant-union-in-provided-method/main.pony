"""
A provided method has the same type whether the call is through the class or
through the trait, also if a type argument makes a member of a union redundant.
"""

trait N
  fun num(): U8

class C is N
  let n: U8 = 7
  fun num(): U8 => n

trait G[T: N #read]
  fun f(t: T): ((T, U8) | (N box, U8)) => (t, 9)
  fun g(x: ((T, U8) | (N box, U8))): U8 =>
    match x
    | (let a: N box, let b: U8) => a.num() + b
    end

class Q is G[C ref]
class R is G[(C ref | N box)]

actor Main
  new create(env: Env) =>
    let q: Q = Q
    let gq: G[C ref] = q
    (let a, let b) = q.f(C)
    env.out.print(a.num().string() + b.string())
    env.out.print(q.g(gq.f(C)).string() + " " + gq.g(q.f(C)).string())
    env.out.print(q.g((C, 3)).string() + " " + gq.g((C, 4)).string())

    let r: R = R
    let gr: G[(C ref | N box)] = r
    (let c, let d) = r.f(C)
    env.out.print(c.num().string() + d.string())
    env.out.print(r.g(gr.f(C)).string() + " " + gr.g(r.f(C)).string())

    let l = {(q': Q box): U8 => (let i, let j) = q'.f(C); i.num() + j }
    env.out.print(l(q).string())
