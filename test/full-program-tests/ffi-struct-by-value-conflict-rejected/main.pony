use "geometry"
use @count[F64](p: Point \by_value\)
use @count_with_result[None](p: Point \by_value\, x: F64)
use @size[F64](p: Point \by_value\, scale: F64)
use @passing[F64](p: Point \by_value\, q: Point \by_value\)
use @result[Point \by_value\](p: Point \by_value\)
use @result_size[F64](p: Point \by_value\)

// Two packages call C functions that they declare in different ways.
actor Main
  new create(env: Env) =>
    let p: Point = Point
    @count(p)
    @count_with_result(p, 1)
    @size(p, 1)
    @passing(p, p)
    @result(p)
    @result_size(p)
    Calls(p)
