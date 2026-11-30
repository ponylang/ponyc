// T's f() casts x to Stringable val. It is checked once, in T, where x is an
// A that need not be Stringable, so the cast is not redundant. C is T[U8], and
// for C the cast succeeds. Expects the program to compile and print 7.
trait T[A: Any val]
  fun f(x: A): String => try (x as Stringable val).string() else "no" end
class C is T[U8]
  new create() => None
actor Main
  new create(env: Env) => env.out.print(C.f(7))
