"""
C calls a method of a `\c_api\` type by the type's name, an underscore and the
method's name. The methods here have names that look like the end of the symbols
that ponyc makes for other methods of the same type. Each call from C has to run
the method with that name. `lib` has the same methods, because the symbols for an
imported package's methods have the package in them too.

`Main` is a `\c_api\` type too. The runtime calls one of its methods by the
symbol that ponyc makes. If that symbol changes, the program doesn't link.

The exit code has one bit for each method that is wrong.
"""

use lib = "lib"
use @call_mul[I64](x: I64, y: I64)
use @call_lib_mul[I64](x: I64, y: I64)
use @call_lib_bare[I64](x: I64)
use @call_scale[I64](x: I64)
use @call_count[I64](c: Counter)

primitive \c_api\ Math
  fun val add(x: I64, y: I64): I64 => x + y
  fun val val_add_www(x: I64, y: I64): I64 => x * y

  fun @inc(x: I64): I64 => x + 1
  fun val inc_ww(x: I64): I64 => x * 100

class \c_api\ Counter
  var _n: I64 = 7

  fun box count(): I64 => _n
  fun ref box_count_w(): I64 => _n * 10

actor \c_api\ Main
  new create(env: Env) =>
    var code: I32 = 0

    if @call_mul(6, 7) != 42 then code = code + 1 end
    if Math.add(6, 7) != 13 then code = code + 2 end
    if @call_scale(5) != 500 then code = code + 4 end
    if Math.inc(5) != 6 then code = code + 8 end

    let counter: Counter ref = Counter
    if @call_count(counter) != 70 then code = code + 16 end
    if counter.count() != 7 then code = code + 32 end

    if (@call_lib_mul(6, 7) != 420) or (@call_lib_bare(1) != 33) then
      code = code + 64
    end
    if (lib.Math.add(6, 7) != 130) or (lib.Bare.c_api(1) != 101) or
      (lib.GenericBare.c_api[U8](1) != 201)
    then
      code = code + 128
    end

    env.exitcode(code)

  fun tag answer(): I64 => 42
