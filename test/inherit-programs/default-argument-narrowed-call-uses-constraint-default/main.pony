// T.run calls a.greet() with no argument inside an iftype on (A, B). The call
// is written in T, where A is bounded by Greeter, so it uses Greeter's default
// both for G2, which fixes A to Hi, and for Gen, which leaves A generic.
// Expects iface default, then "-" for G2[String], then iface default.
interface val Greeter
  fun greet(x: String = "iface default"): String
primitive Hi is Greeter
  fun greet(x: String = "Hi default"): String => x
trait T[A: Greeter val, B: Any val]
  fun run(a: A): String =>
    iftype (A, B) <: (Hi, U8) then a.greet() else "-" end
class G2[Bx: Any val] is T[Hi, Bx]
  new create() => None
class Gen[Ax: Greeter val, Bx: Any val] is T[Ax, Bx]
  new create() => None
actor Main
  new create(env: Env) =>
    env.out.print(G2[U8].run(Hi))
    env.out.print(G2[String].run(Hi))
    env.out.print(Gen[Hi, U8].run(Hi))
