use @other_build[I32]() if "other_build"
use @other_build_none[None]() if "other_build"
use @other_build_by_value[None](p: Point \by_value\) if "other_build"
use @this_build[I32](x: I32) if "other_build"
use @this_build[I32]() if not "other_build"
use @pony_exitcode[None](code: I32)

struct Point
  var x: F64 = 0
  var y: F64 = 0

interface tag Answer
  fun tag answer(): I32
  be exit()

primitive P
  // The variable has the type of the literal for the other build, and not a
  // union.
  fun only_literal(): I32 =>
    let lambda =
      ifdef "other_build" then
        {(): I32 =>
          let point: Point = Point
          @other_build_by_value(point)
          @other_build() + @this_build(1)
        }
      else
        return @this_build()
      end
    lambda()

// The type of an `ifdef` with a literal in each branch is the union of the
// types of both. The FFI calls in the literal for the other build must not get
// into the program: C has no function with a name that starts with
// `other_build`, and `this_build` has other parameters there. The exit code is
// 1 if every check passes.
actor Main
  new create(env: Env) =>
    let lambda =
      ifdef "other_build" then
        {(): I32 =>
          let point: Point = Point
          @other_build_none()
          @other_build_by_value(point)
          let nested = {(): I32 => @other_build()}
          @other_build() + @this_build(1) + nested()
        }
      else
        {(): I32 => @this_build()}
      end

    let literal: Answer =
      ifdef "other_build" then
        object
          fun tag answer(): I32 =>
            if @other_build() == 1 then @this_build(2) else 0 end
          be exit() => @pony_exitcode(@other_build())
        end
      else
        object
          fun tag answer(): I32 => @this_build()
          be exit() => @pony_exitcode(1)
        end
      end

    // This literal is a primitive, and the runtime calls these methods of one.
    let primitive_literal: Any val =
      ifdef "other_build" then
        object
          fun _init() => @other_build()
          fun _final() => @other_build()
        end
      else
        None
      end

    // The call runs the default argument of the literal in this build.
    let default =
      ifdef "other_build" then
        object
          fun apply(f: {(): I32} val = {(): I32 => 7}): I32 => f()
        end
      else
        object
          fun apply(f: {(): I32} val = {(): I32 => 7}): I32 => f()
        end
      end

    if (lambda() == 7) and (literal.answer() == 7) and (default() == 7) and
      (primitive_literal is None) and (P.only_literal() == 7)
    then
      literal.exit()
    end
