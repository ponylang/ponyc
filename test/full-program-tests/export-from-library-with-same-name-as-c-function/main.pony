"""
`lib` exports `Calc.go`, which is `Calc_go` in its own C files, and also has a C
function `Calc_go`. The two have different symbols, because `lib` isn't the
program's own package. In a C file in `lib` that includes `export.h`, `Calc_go`
is the method.

The exit code has one bit for each call that returned the wrong value.
"""

use "lib"
use @method_from_c[I32]()

actor Main
  new create(env: Env) =>
    var code: I32 = 0
    if CFunction() != 7 then code = code + 1 end
    if @method_from_c() != 1 then code = code + 2 end
    if MethodFromC() != 1 then code = code + 4 end
    env.exitcode(code)
