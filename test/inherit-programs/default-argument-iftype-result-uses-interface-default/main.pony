// T.run sets g from an iftype on A: mk(), which T declares as returning
// Greeter, or Hi. g.greet() takes Greeter's default, even for C, which is T[Hi]
// and whose mk() returns Hi, so both branches give a Hi. Expects iface default.
interface val Greeter
  fun greet(x: String = "iface default"): String
primitive Hi is Greeter
  fun greet(x: String = "Hi default"): String => x
trait T[A: Any val]
  fun mk(): Greeter val
  fun run(): String =>
    let g = iftype A <: U8 then mk() else Hi end
    g.greet()
class C is T[Hi]
  new create() => None
  fun mk(): Hi => Hi
actor Main
  new create(env: Env) => env.out.print(C.run())
