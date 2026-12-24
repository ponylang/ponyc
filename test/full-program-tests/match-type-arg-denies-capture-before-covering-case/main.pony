// With A as C box, the first case would take a C ref out of a C box, which
// isn't safe, and every value reaches it. The later case that takes every
// value doesn't help: leaving the first one out would send a C ref, which it
// can match safely, to the wrong case.
class C

primitive P
  fun f[A](x: (A | C ref)): String =>
    match x
    | let c: C ref => "ref"
    | let t: Any tag => "any"
    else
      "else"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f[C box](C))
