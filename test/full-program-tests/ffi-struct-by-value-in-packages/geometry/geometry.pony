use @point_sum[F64](p: Point \by_value\)
// The program declares `area` with other parameters. That's only an error if
// both packages call it.
use @area[F64](p: Point \by_value\, scale: F64)
use @point_make[Point \by_value\](x: F64, y: F64)

struct Point
  var x: F64 = 0
  var y: F64 = 0

primitive PointSum
  fun apply(p: Point): F64 => @point_sum(p)

primitive PointMake
  fun apply(x: F64, y: F64): Point => @point_make(x, y)

primitive DefaultSum
  fun apply(p: Point = @point_make(3, 4)): F64 => p.x + p.y
