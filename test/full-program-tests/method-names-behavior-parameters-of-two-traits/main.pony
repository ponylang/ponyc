// Don't change the parameter types or their order. If the trace kind of a val
// object were `i`, the mangle of `I32`, the parameters of `T1.f` and `T2.f`
// would both be piiopiio in the mangled name.
trait tag T1
  be f(a: (None | String | Array[U8] val), b: I32, c: String)

trait tag T2
  be f(a: I32, b: String, c: (None | String | Array[U8] val))

actor A is (T1 & T2)
  let _out: OutStream
  new create(out: OutStream) => _out = out
  be f(a: Any val, b: Any val, c: Any val) =>
    _out.print(Show(a) + " " + Show(b) + " " + Show(c))

primitive Show
  fun apply(x: Any val): String =>
    match x
    | let s: Stringable val => s.string()
    else "?" end

actor Main
  new create(env: Env) =>
    let a = A(env.out)
    let t1: T1 = a
    t1.f("a", 1, "c")
    let t2: T2 = a
    t2.f(2, "b", "c")
