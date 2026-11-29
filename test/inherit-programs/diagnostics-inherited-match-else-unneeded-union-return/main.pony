// bar() is checked once, in T, where foo() can return None, so the else is
// needed. C's foo() returns U8, so for C the else never runs. Expects u8 3.
trait T
  fun foo(): (U8 | None)
  fun bar(): String =>
    match foo() | let u: U8 => "u8 " + u.string() else "none" end
class C is T
  new create() => None
  fun foo(): U8 => 3
actor Main
  new create(env: Env) => env.out.print(C.bar())
