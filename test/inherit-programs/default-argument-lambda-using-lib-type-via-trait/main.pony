// A lib trait's default argument is a lambda that calls lib's Helper. It is
// checked once, in lib, and C uses the class it makes. The program calls
// show("c") through an l.T reference to C; expects "lib:c".
use l = "lib"

class C is l.T

actor Main
  new create(env: Env) =>
    let t: l.T = C
    env.out.print(t.show("c"))
