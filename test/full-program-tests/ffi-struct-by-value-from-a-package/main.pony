// ponyc writes C code for these calls, with a struct for Point in it.
use "geo_metry"
use @point_sum[F64](p: Point \by_value\)
use @point_make[Point \by_value\](x: F64, y: F64)

actor Main
  new create(env: Env) =>
    let p: Point = Point
    p.x = 1
    p.y = 2
    let q = @point_make(3, 4)

    if (@point_sum(p) == 3) and (q.x == 3) and (q.y == 4) then
      env.exitcode(1)
    end
