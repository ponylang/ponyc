// Main reaches Foo as Foo ref before T's methods do. C's v returns a Foo
// val, so the match and the `as` take the Foo val case. Expects "foo foo".
class Foo

trait T
  fun v(): (Foo val | None)
  fun w(): String => match v() | let x: Foo val => "foo" else "else" end
  fun a(): String => try v() as Foo val; "foo" else "error raised" end

class C is T
  fun v(): Foo val => recover Foo end

actor Main
  new create(env: Env) =>
    let scratch = Foo
    env.out.print(C.w() + " " + C.a())
