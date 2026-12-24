// The calls of P.f in packages a and b have type arguments that print the same:
// each package has its own class C. The case is unsafe for each, so it has two
// errors.
use a = "./a"
use b = "./b"

actor Main
  new create(env: Env) =>
    env.out.print(a.CallA())
    env.out.print(b.CallB())
