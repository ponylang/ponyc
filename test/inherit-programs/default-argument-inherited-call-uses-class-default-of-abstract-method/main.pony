// T.bar calls foo() with no argument. T declares foo with default "trait", and
// C implements foo with default "class". C.bar() runs C's foo with C's default;
// expects class.
trait T
  fun foo(x: String = "trait"): String
  fun bar(): String => foo()
class C is T
  new create() => None
  fun foo(x: String = "class"): String => x
actor Main
  new create(env: Env) => env.out.print(C.bar())
