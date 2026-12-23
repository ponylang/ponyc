// The unions in the methods of `B` and `D` are passed the same way. So `f`,
// `bool` and `float` have one mangled name in both traits. `element` takes a
// tuple, so it has a different name in each. For the calls on `(B & A)`, the
// compiler adds forwarding methods for `B`'s methods to `C`, and `C`'s methods
// can't take None. The calls through `D` must still run `C`'s methods. Don't
// reorder the calls in `create`: the compiler must reach `B`'s methods before
// `D`'s.
trait val A
  fun f(x: U8): U8
  fun bool(x: Bool): String
  fun float(x: F64): String
  fun element(x: (U8, U8)): U8

trait val B
  fun f(x: (U8 | None)): U8
  fun bool(x: (Bool | None)): String
  fun float(x: (F64 | None)): String
  fun element(x: ((U8 | None), U8)): U8

trait val D
  fun f(x: (U8 ref | U8 val)): U8
  fun bool(x: (Bool ref | Bool val)): String
  fun float(x: (F64 ref | F64 val)): String
  fun element(x: ((U8 ref | U8 val), U8)): U8

class val Both is (A & B)
  fun f(x: (U8 | None)): U8 => 1
  fun bool(x: (Bool | None)): String => ""
  fun float(x: (F64 | None)): String => ""
  fun element(x: ((U8 | None), U8)): U8 => 1

class val C is (A & D)
  fun f(x: U8 box): U8 => x + 1
  fun bool(x: Bool box): String => x.string()
  fun float(x: F64 box): String => x.string()
  fun element(x: (U8 box, U8)): U8 => x._1 + x._2
  fun val hop(env: Env) => Use(this, env)

primitive Use
  fun apply(d: D, env: Env) =>
    env.out.print(d.f(U8(4)).string())
    env.out.print(d.bool(true))
    env.out.print(d.float(F64(1.5)))
    env.out.print(d.element((U8(4), 3)).string())

actor Main
  new create(env: Env) =>
    go(Both)
    later(env)

  fun go(x: (B & A)) =>
    x.f(None)
    x.bool(None)
    x.float(None)
    x.element((None, 1))

  fun later(env: Env) => C.hop(env)
