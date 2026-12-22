// x.greet() omits its argument. x is typed (Waver & Greeter) in r1 and
// (Greeter & Waver) in r2, and as a type parameter bounded by the same
// intersections in r3 and r4. Each call must use the default of the first
// member that is written, not Hi's: the program prints
// Waver default / Greeter default, twice.
interface val Greeter
  fun greet(x: String = "Greeter default"): String
interface val Waver
  fun greet(x: String = "Waver default"): String
primitive Hi is (Greeter & Waver)
  fun greet(x: String = "Hi default"): String => x
primitive G
  fun r1(x: (Waver & Greeter)): String => x.greet()
  fun r2(x: (Greeter & Waver)): String => x.greet()
  fun r3[A: (Waver & Greeter)](x: A): String => x.greet()
  fun r4[A: (Greeter & Waver)](x: A): String => x.greet()
actor Main
  new create(env: Env) =>
    env.out.print(G.r1(Hi) + " / " + G.r2(Hi))
    env.out.print(G.r3[Hi](Hi) + " / " + G.r4[Hi](Hi))
