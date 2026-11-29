// f()'s default argument calls A.name() in a branch that runs only when A is
// P. Bar fills A with U8, which has no name(), so that branch can't run for a
// call on Bar, directly or through a Foo[U8]. Expects "other" twice and no
// error.
primitive P
  fun name(): String => "P"

trait Foo[A: Any val]
  fun f(s: String = iftype A <: P then A.name() else "other" end): String => s

class Bar is Foo[U8]
  new create() => None

actor Main
  new create(env: Env) =>
    env.out.print(Bar.f())
    let t: Foo[U8] = Bar
    env.out.print(t.f())
