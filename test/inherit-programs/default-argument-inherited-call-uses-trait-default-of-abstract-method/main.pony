// T.bar calls foo() with no argument. T declares foo with default "trait", and
// C implements foo with default "class". C.bar() uses T's default, since bar
// is written in T; expects trait.
trait T
  fun foo(x: String = "trait"): String
  fun bar(): String => foo()
class C is T
  new create() => None
  fun foo(x: String = "class"): String => x
actor Main
  new create(env: Env) => env.out.print(C.bar())
