// Each class uses itself with an alias of its own type argument. After the
// first time, that's the same type again, so there are only a few classes to
// compile.

type Opt[X] is (X | None)
type Id[X] is X

class D[A]
  fun go(n: USize): USize =>
    if n == 0 then 0 else 1 + D[Opt[A]].go(n - 1) end

class E[A]
  fun go(n: USize): USize =>
    if n == 0 then 0 else 1 + E[Id[A]].go(n - 1) end

actor Main
  new create(env: Env) =>
    env.out.print(D[U8].go(5).string())
    env.out.print(E[U8].go(6).string())
