// f() is checked once, in T, where g() is partial. C overrides g() without ?,
// so for C the g()? call never raises. Expects no error, and 1.
trait T
  fun g(): U8 ?
  fun f(): U8 ? => g()?
class C is T
  new create() => None
  fun g(): U8 => 1
actor Main
  new create(env: Env) => try env.out.print(C.f()?.string()) end
