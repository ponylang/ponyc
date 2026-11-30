// C's _final() calls f(), which C gets from T. f()'s try sends ping() in its
// else clause. C's g() can't error, so in C's f() the else can't run, but the
// try still counts as sending. Expects the _final error at C's f() call.
actor A
  be ping() => None

trait T
  fun g(): U8 ?
  fun f(a: A) =>
    try
      this.g()?
    else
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
