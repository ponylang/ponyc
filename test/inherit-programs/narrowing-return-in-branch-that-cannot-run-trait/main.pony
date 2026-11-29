// Foo's f returns a from an iftype branch that narrows A to U8. f is checked
// once, in Foo, where a is a U8 in that branch, so the return is valid. Bar
// gives String for A, so the branch can't run for Bar. Expects the program to
// build and f to return 0.
trait Foo[A: Any val]
  fun f(a: A): U8 =>
    iftype A <: U8 val then
      return a
    end
    0

class Bar is Foo[String]
  new create() => None

actor Main
  new create(env: Env) => env.out.print(Bar.f("s").string())
