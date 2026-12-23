// A program has one type descriptor for `W[String iso]` and `W[String iso^]`,
// but neither is a subtype of the other. A forwarding method that unboxes a
// tuple must accept a tuple with either one. Don't reorder the calls in
// `create`: the compiler must reach `W[String iso^]` in `Pair` before
// `W[String iso]` in `ResultC.f`, and `W[String iso]` in `Take` before
// `W[String iso^]` in `ParamC.f`.
class val W[A: Any #any]

trait val Result
  fun f(): (Any val, Any val)

class val ResultC is Result
  fun f(): ((W[String iso], U8) | (String, String)) => (W[String iso], 1)

primitive Pair[A: Any #any]
  fun apply(): (W[A^], U8) => (W[A^], 9)

trait val Param
  fun f(p: ((W[String iso^], U16) | (W[String iso^], String))): String

class val ParamC is Param
  fun f(p: (W[String iso^], (U16 | String))): String =>
    match p._2
    | let n: U16 => n.string()
    | let s: String => s
    end

primitive Take
  fun apply(): (W[String iso], U16) => (W[String iso], 8)

actor Main
  new create(env: Env) =>
    env.out.print(Pair[String iso]()._2.string())
    env.out.print(Take()._2.string())
    result(env)
    param(env)

  fun result(env: Env) =>
    let t: Result = ResultC

    match t.f()._2
    | let s: String => env.out.print("string " + s)
    | let n: U8 => env.out.print(n.string())
    else
      env.out.print("wrong")
    end

  fun param(env: Env) =>
    let t: Param = ParamC
    env.out.print(t.f((W[String iso^], 2)))
    env.out.print(t.f((W[String iso^], "s")))
