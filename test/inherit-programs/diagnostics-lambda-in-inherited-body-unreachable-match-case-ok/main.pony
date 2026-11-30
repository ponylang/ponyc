// A lambda in Foo's f() matches x as U8 or String. It is checked once, in Foo,
// where A can be either; C fills A with U8. Expects the program to compile and
// print "u", with no error.
trait Foo[A: (U8 val | String val)]
  fun f(x: A): (String | None) =>
    let g = {(): (String | None) =>
      match x
      | let u: U8 => "u"
      | let s: String => s
      end}
    g()

class C is Foo[U8]
  new create() => None

actor Main
  new create(env: Env) =>
    env.out.print(C.f(3).string())
