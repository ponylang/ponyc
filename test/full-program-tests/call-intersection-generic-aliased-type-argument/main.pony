// The type argument of the call is an X iso!, which is an X tag. The method of
// Only2 can't take that, so the call doesn't need it. If the compiler used the
// method with an X tag, the types in Deep would grow until the limit.
class X
interface I1
  fun f[B: X tag](x: B): String
interface I2
  fun f[B: X val](x: B): String
class Both
  fun f[B: X #share](x: B): String => "both"
class Only2
  fun f[B: X val](x: B): String => Deep.f[B](3)
primitive Deep
  fun f[A](n: U32): String => if n == 0 then "end" else f[Array[A]](n - 1) end
primitive R[A: X iso]
  fun go(x: (I1 & I2), a: A!): String => x.f[A!](a)
actor Main
  new create(env: Env) =>
    let o: I2 = Only2
    env.out.print(R[X iso].go(Both, X))
