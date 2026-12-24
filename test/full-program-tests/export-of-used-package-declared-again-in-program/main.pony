"""
The program's own C file includes the header of a package and also declares a
function from it. That's an error. The file does the same with a function in the
program's own `export.h`, which is allowed.
"""

use "lib"
use @from_c[I32]()

primitive \c_api\ Own
  fun f(): I32 => 1

actor Main
  new create(env: Env) =>
    env.exitcode(@from_c())
