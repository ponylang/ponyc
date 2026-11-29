// C provides T as both T[U8] and T[U16] and takes T's name(), which doesn't
// use A. A type that takes a trait's method body under two sets of type
// arguments must define the method itself, whether or not the body uses
// them. Expects the error for name().
trait T[A: Any val]
  fun name(): String => "n"

trait TA is T[U8]
trait TB is T[U16]

class C is (TA & TB)
  new create() => None

actor Main
  new create(env: Env) => env.out.print(C.name())
