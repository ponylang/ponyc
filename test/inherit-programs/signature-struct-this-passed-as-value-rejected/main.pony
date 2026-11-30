// m() passes `this` to a function that takes a T. A struct is not a T, so S
// can't take m(). Expects the error.
primitive P
  fun apply(t: T box): String => t.n()

trait T
  fun n(): String => "n"
  fun m(): String =>
    P(this)

struct S is T
  new create() => None

actor Main
  new create(env: Env) => env.out.print(S.n())
