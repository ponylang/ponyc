// g is (Greeter val | Hi). A call on a union receiver runs the default of the
// object's own method, and not that of the union's first member, Greeter;
// expects Hi default.
interface val Greeter
  fun greet(x: String = "iface default"): String
primitive Hi is Greeter
  fun greet(x: String = "Hi default"): String => x
actor Main
  new create(env: Env) =>
    let g: (Greeter val | Hi) = Hi
    env.out.print(g.greet())
