// C's f passes its own type parameter A as C's type argument. In the inner
// call, x has type A, so passing a (7) as x compiles.
class C[X: Stringable val]
  fun f[A: Stringable val](a: A, x: X, depth: U8): String =>
    if depth > 0 then
      C[A].f[U8](1, a, depth - 1) + x.string()
    else
      x.string()
    end

actor Main
  new create(env: Env) =>
    env.out.print(C[String].f[U32](7, "ok", 1))
