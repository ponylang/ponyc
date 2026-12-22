## Fix compiler errors and crashes for `\by_value\` FFI calls

If a parameter or the result of a C function was a `\by_value\` struct, you could only call the function from the program's own package. A call in any other package failed to compile with an error such as "FFI thunk '__pony_thunk_point_sum' not found". Now it works in every package:

```pony
use @point_sum[F64](p: Point \by_value\)

struct Point
  var x: F64 = 0
  var y: F64 = 0

primitive PointSum
  fun apply(p: Point): F64 => @point_sum(p)
```

The compiler also ignored the `if` condition of a `\by_value\` declaration. If you had one for each platform, a call could use the declaration for another platform, or the compiler could crash:

```pony
use @window_move[None](p: Point \by_value\, flags: U32) if windows
use @window_move[None](p: Point \by_value\) if not windows

primitive MoveWindow
  fun apply(p: Point) =>
    ifdef windows then
      @window_move(p, 0)
    else
      @window_move(p)
    end
```

The compiler now uses the declaration whose condition is true for the build.

If two packages call the same C function with a `\by_value\` struct, their declarations now need the same number of parameters, types of the same sizes, and `\by_value\` in the same places. Otherwise, you get an error. Some programs with `\by_value\` in only one of the two declarations compiled before, although only one of the calls could be right. The compiler doesn't compare the structs.
