// The eq of Pr takes only a Tr, and Pr isn't one. So the case Pr takes no
// value, and a Pr reaches the capture, which is unsafe when A is C val.
trait Tr
primitive Pr
  fun eq(that: Tr val): Bool => this is that
  fun ne(that: Tr val): Bool => not eq(that)
primitive Q is Tr
class C

primitive P
  fun f[A](x: (A | Pr | Q)): String =>
    match x
    | Pr => "Pr value"
    | let c: (C ref | Pr) => "C ref or Pr"
    else "else"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f[U8](Pr))
    env.out.print(P.f[C val](Pr))
