// The match is in the package p, and the program uses its type only through
// Outer. The error says that the program uses that type.
use "p"

class Outer[A]
  let inner: Inner[A] = Inner[A]

  fun show(x: (A | None)): String =>
    inner.show(consume x)

actor Main
  new create(env: Env) =>
    env.out.print(Outer[D box].show(D))
