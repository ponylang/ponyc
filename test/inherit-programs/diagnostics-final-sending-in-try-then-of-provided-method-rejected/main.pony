// C's _final() calls f(), which C gets from T. f()'s try has an else and
// sends ping() in its then clause. C's g() can't error, so in C's f() the try
// can't error, but it still sends. Expects the _final error at C's f() call.
actor A
  be ping() => None

trait T
  fun g(): U8 ?
  fun f(a: A) =>
    try
      this.g()?
    else
      None
    then
      a.ping()
    end

class C is T
  let _a: A
  new create(a: A) => _a = a
  fun g(): U8 => 1
  fun _final() => f(_a)

actor Main
  new create(env: Env) =>
    C(A)
