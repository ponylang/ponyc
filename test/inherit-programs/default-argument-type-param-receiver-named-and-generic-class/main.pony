// T.run calls a.greet() with no argument, where a's type A is bounded by
// Greeter. Both C, which is T[Hi], and G[Hi] run Hi's own default.
interface val Greeter
  fun greet(x: String = "iface default"): String

primitive Hi is Greeter
  fun greet(x: String = "Hi default"): String => x

trait T[A: Greeter val]
  fun run(a: A): String => a.greet()

class C is T[Hi]
class G[B: Greeter val] is T[B]

actor Main
  new create(env: Env) =>
    env.out.print("C:    " + C.run(Hi))
    env.out.print("G[Hi]: " + G[Hi].run(Hi))
