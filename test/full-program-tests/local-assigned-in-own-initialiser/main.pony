// A local can be assigned inside its own initialiser, including in the
// receiver of a constructor that initialises it.
class C
  let n: U8

  new create(n': U8 = 0) =>
    n = n'

actor Main
  new create(env: Env) =>
    var x: C = (x = C(1); env.out.print(x.n.string()); C(2))
    env.out.print(x.n.string())
    var y: C = (y = C(3); env.out.print(y.n.string()); C).create(4)
    env.out.print(y.n.string())
    (var a: C, var b: C) = (a = C(5); env.out.print(a.n.string()); (C(6), C(7)))
    env.out.print(a.n.string() + " " + b.n.string())
    (var z: C) = (z = C(8); env.out.print(z.n.string()); C(9))
    env.out.print(z.n.string())
