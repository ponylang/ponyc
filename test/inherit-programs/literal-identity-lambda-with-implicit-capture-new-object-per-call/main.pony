// The lambda in g captures the parameter x without listing it, so the one
// class it makes has a field for x, and each call to g makes a new object
// holding that call's x. C and D both use that class. The test expects each
// call to add its own x, printing "11 21".
trait T
  fun app(f: {(U64): U64} val): U64 => f(1)
  fun g(x: U64): U64 => app({(y) => x + y})
class val C is T
  new val create() => None
class val D is T
  new val create() => None
actor Main
  new create(env: Env) =>
    env.out.print(C.g(10).string() + " " + D.g(20).string())
