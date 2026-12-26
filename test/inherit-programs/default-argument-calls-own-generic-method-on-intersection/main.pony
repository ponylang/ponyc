// A default argument can call its own generic method on an intersection when
// the call supplies the parameter: the default argument isn't used there. Each
// line prints the value of one form. A call that leaves the argument out runs
// C's method with C's default, which is the same expression as T1's. The method
// returns the argument.
trait T1
  fun partial[A: Any val](x: U8 = P.c()~partial[U8](1)()): U8

  fun partial_named[A: Any val](
    x: U8 = P.c()~partial_named[U8](where x = 2)())
    : U8

  fun named[A: Any val](x: U8 = P.c().named[U8](where x = 3)): U8

  fun inferred[A: Any val](a: A, x: U8 = P.c()~inferred(U8(0), 4)()): U8

  fun through_other[A: Any val](x: U8 = P.other(P.c())): U8

  fun chain[A: Any val](x: U8 = (P.c().>chain[U8](5); 6)): U8

trait T2
  fun partial[A: Any val](x: U8 = 10): U8
  fun partial_named[A: Any val](x: U8 = 10): U8
  fun named[A: Any val](x: U8 = 10): U8
  fun inferred[A: Any val](a: A, x: U8 = 10): U8
  fun through_other[A: Any val](x: U8 = 10): U8
  fun chain[A: Any val](x: U8 = 10): U8

class C is (T1 & T2)
  new create() => None

  fun partial[A: Any val](x: U8 = P.c()~partial[U8](1)()): U8 => x

  fun partial_named[A: Any val](
    x: U8 = P.c()~partial_named[U8](where x = 2)())
    : U8
  =>
    x

  fun named[A: Any val](x: U8 = P.c().named[U8](where x = 3)): U8 => x

  fun inferred[A: Any val](a: A, x: U8 = P.c()~inferred(U8(0), 4)()): U8 => x

  fun through_other[A: Any val](x: U8 = P.other(P.c())): U8 => x

  fun chain[A: Any val](x: U8 = (P.c().>chain[U8](5); 6)): U8 => x

primitive P
  fun c(): (T1 & T2) => C

  fun other(t: (T1 & T2), y: U8 = P.c()~through_other[U8](7)()): U8 => y

actor Main
  new create(env: Env) =>
    let c = P.c()
    env.out.print("partial " + c.partial[U8]().string())
    env.out.print("partial_named " + c.partial_named[U8]().string())
    env.out.print("named " + c.named[U8]().string())
    env.out.print("inferred " + c.inferred(U8(0)).string())
    env.out.print("through_other " + c.through_other[U8]().string())
    env.out.print("chain " + c.chain[U8]().string())
