"""
The exported types here have `compile_intrinsic` methods, which have no C
function. The program can have C functions with the names that these methods
would have in C, such as `Plat_linux`.

The exit code has one bit for each call that returned the wrong value.
"""

use @Plat_linux[I32]()
use @Ptr_is_null[I32]()
use @Dno_observe[I32]()

type \c_api\ Plat is Platform
type \c_api\ Ptr is Pointer[U8]
type \c_api\ Dno is DoNotOptimise

actor Main
  new create(env: Env) =>
    var code: I32 = 0
    if @Plat_linux() != 10 then code = code + 1 end
    if @Ptr_is_null() != 20 then code = code + 2 end
    if @Dno_observe() != 30 then code = code + 4 end
    env.exitcode(code)
