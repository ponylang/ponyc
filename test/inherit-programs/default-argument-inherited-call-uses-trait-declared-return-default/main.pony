// T.run calls g().greet(), and T declares g() as returning Greeter. C's g()
// returns Hi, but C.run() uses Greeter's default, as does a call to greet() on
// g() through T. Expects iface default twice.
interface Greeter
  fun greet(x: String = "iface default"): String
class Hi is Greeter
  new create() => None
  fun greet(x: String = "Hi default"): String => x
trait T
  fun g(): Greeter
  fun run(): String => g().greet()
class C is T
  new create() => None
  fun g(): Hi => Hi
actor Main
  new create(env: Env) =>
    env.out.print(C.run())
    let t: T = C
    env.out.print(t.g().greet())
