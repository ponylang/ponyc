use @make[Point \by_value\]()

struct Point
  var x: F64 = 1
  var y: F64 = 2

// The result type at the call isn't the declared one, and nothing else in the
// program uses the declared one.
actor Main
  new create(env: Env) =>
    @make[None]()
