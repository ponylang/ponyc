use "geometry"
use @point_sum[F64](p: Pair \by_value\)
use @area[F64](p: Pair \by_value\, a: F64, b: F64, c: F64, d: F64)
  if "area_takes_numbers"
use @area[F64](p: Pair \by_value\) if not "area_takes_numbers"
use @pony_exitcode[None](code: I32)

// Packages other than the program's own can call a C function with a struct
// that's passed by value. The exit code is 1 if every check passes. Otherwise,
// it's the number of a failed check.
actor Main
  var _result: I32 = 1

  new create(env: Env) =>
    let point: Point = Point
    point.x = 1
    point.y = 2
    let pair: Pair = Pair

    check(2, PointSum(point) == 3)
    let made = PointMake(3, 4)
    check(3, (made.x == 3) and (made.y == 4))

    // This package has its own type for the same C struct.
    check(4, @point_sum(pair) == 11)

    // The call is in a default argument, and that's generated in this package.
    check(5, DefaultSum() == 7)

    // Only one of the two declarations is for this build.
    ifdef not "area_takes_numbers" then
      check(6, @area(pair) == 30)
    end
    @pony_exitcode(_result)

  fun ref check(number: I32, passed: Bool) =>
    if not passed then _result = number end

struct Pair
  var a: F64 = 5
  var b: F64 = 6
