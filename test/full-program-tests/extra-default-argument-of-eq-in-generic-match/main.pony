// A match on a value calls eq with one argument.
class val C
  let n: U8
  new val create(n': U8) => n = n'
  fun eq(that: C box, strict: Bool = true): Bool => strict and (n == that.n)
  fun ne(that: C box): Bool => not eq(that)

primitive G
  fun same[A: Equatable[A] #read](x: A, y: A): Bool =>
    match x
    | y => true
    else
      false
    end

actor Main
  new create(env: Env) =>
    env.out.print(G.same[C](C(1), C(1)).string())
    env.out.print(G.same[C](C(1), C(2)).string())
