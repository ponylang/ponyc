// I's f() casts x to Stringable val. It is checked once, in I, where x is an
// A that need not be Stringable, so the cast is not redundant. C is I[U8], and
// for C the cast succeeds. Expects the program to compile and print 7.
interface I[A: Any val]
  fun f(x: A): String => try (x as Stringable val).string() else "no" end
class C is I[U8]
  new create() => None
actor Main
  new create(env: Env) => env.out.print(C.f(7))
