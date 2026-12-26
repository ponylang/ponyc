// A default argument can call its own method on a union with an intersection in
// it, when the call supplies the parameter. Make has a constructor, so N.f
// needs a concrete type argument. Made isn't one, so the call is checked
// with B.f. The call in Main runs NN's method with NN's default, which is the
// same as N's, and prints the argument plus 1.
interface val Make
  new val create()
primitive MadeA
primitive MadeB
type Made is (MadeA | MadeB)
trait val M
  fun f[A: Made](x: U8 = 5): U8
trait val N
  fun f[A: Make val](x: U8 = P.r()~f[Made](1)()): U8
trait val B
  fun f[A: Made](x: U8): U8
type R is (M | (N & B))
class val MM is M
  new val create() => None
  fun f[A: Made](x: U8 = 5): U8 => x
primitive P
  fun r(): R => MM
class val NN is N
  new val create() => None
  fun f[A: Make val](x: U8 = P.r()~f[Made](1)()): U8 => x + 1
actor Main
  new create(env: Env) =>
    let n: N = NN
    env.out.print(n.f[MadeA]().string())
