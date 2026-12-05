// A value whose type is an intersection that holds a machine word is a boxed
// machine word. An FFI call that returns a struct by value still passes its
// scalar arguments as machine words, so the value has to be unboxed.
use "lib:ffi-struct-by-value-intersection-argument-additional"

use @point_make[Point \by_value\](x: F64, y: F64)

struct Point
  var x: F64 = 0
  var y: F64 = 0

actor Main
  new create(env: Env) =>
    let x: (F64 & Any val) = 1.5
    let p = @point_make(x, 2.0)
    env.out.print((p.x + p.y).string())
