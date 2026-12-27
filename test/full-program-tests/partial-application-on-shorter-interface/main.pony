// The lambda's call has no argument for B's last parameter.
class A
  new create() => None
  fun f(a: U8): U8 => a

class B
  new create() => None
  fun f(a: U8, b: U8 = 2): U8 => a + b

interface Short
  fun f(a: U8): U8

primitive P
  fun pa(u: Short): U8 => let g = u~f(); g(1)

actor Main
  new create(env: Env) =>
    env.out.print(P.pa(A).string() + P.pa(B).string())
