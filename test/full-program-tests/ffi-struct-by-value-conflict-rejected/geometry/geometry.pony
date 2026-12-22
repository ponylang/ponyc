use @count[F64](p: Point \by_value\, scale: F64)
use @count_with_result[Point \by_value\](x: F64)
use @size[F64](p: Point \by_value\, scale: F32)
use @passing[F64](p: Point \by_value\, q: Point)
use @result[Point](p: Point \by_value\)
use @result_size[F32](p: Point \by_value\)

struct Point
  var x: F64 = 1
  var y: F64 = 2

primitive Calls
  fun apply(p: Point) =>
    @count(p, 1)
    @count_with_result(1)
    @size(p, 1)
    @passing(p, p)
    @result(p)
    @result_size(p)
