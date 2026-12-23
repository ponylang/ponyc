// For the call on `(P & B)`, the compiler adds a forwarding method for `P.f` to
// `D`. `P.f` takes any object and `D.f` takes a tuple. `C.f` takes a union that
// is passed the same way as an object, so the call through `C` uses that
// forwarding method, which must unbox the tuple. Don't reorder the calls in
// `create`: the compiler must reach `P.f` before `C.f`.
trait val P
  fun f(x: Any val): U32

trait val B
  fun f(x: (U8, U8)): U32

trait val C
  fun f(x: ((U8, U8) | (U8, U16))): U32

class val Both is (P & B)
  fun f(x: Any val): U32 => 0

class val D is (B & C)
  fun f(x: (U8, (U8 | U16))): U32 => x._1.u32()
  fun val hop(): U32 => Use(this)

primitive Use
  fun apply(c: C): U32 => c.f((U8(5), U8(2)))

actor Main
  new create(env: Env) =>
    go(Both)
    later(env)

  fun go(x: (P & B)) => x.f("s")

  fun later(env: Env) => env.out.print(D.hop().string())
