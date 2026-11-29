// An interface default matches an `A #read` value with `let s: String val`.
// A #read can be a String ref, so the capture can't be told apart by
// capability and the program must fail. f is checked once, in the interface,
// so the test expects the error once, at f's text, with no note for C.
interface Foo[A: Any #read]
  fun f(x: A): String =>
    match x
    | let s: String val => "val " + s
    else "other" end
class C is Foo[(String ref | String val)]
  new create() => None
actor Main
  new create(env: Env) =>
    env.out.print(C.f(String.>append("r")))
