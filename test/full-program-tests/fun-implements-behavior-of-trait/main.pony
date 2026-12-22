use @printf[I32](fmt: Pointer[U8] tag, ...)
use @fflush[I32](stream: Pointer[None] tag)

// The two traits keep `A` the only subtype of `T`. With a class among the
// subtypes, the compiler never sends a message directly.
trait tag T
  be none()
  be one(a: String)

actor A is T
  let _out: OutStream
  new create(out: OutStream) => _out = out
  fun tag none() => _show("actor none")
  fun tag one(a: String) => _show("actor " + a)
  be _show(s: String) => _out.print(s)

trait tag U
  be none()
  be one(a: String)

class C is U
  fun tag none() => _show("class none")
  fun tag one(a: String) => _show("class " + a)

  fun tag _show(s: String) =>
    @printf("%s\n".cstring(), s.cstring())
    @fflush(Pointer[None])

actor Main
  new create(env: Env) =>
    let u: U = C
    u.none()
    u.one("one")
    let t: T = A(env.out)
    t.none()
    t.one("one")
