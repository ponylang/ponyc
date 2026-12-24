"""
C code can have its own declarations of the functions in the program's own
`export.h`. Some of these declarations give the function another symbol, so C
calls the function with that symbol.

The exit code has one bit for each call that returned the wrong value.
"""

use @plain[I32]()
use @label[I32]()
use @pragma[I32]()
use @inline_declaration[I32]()
use @static_label[I32]()
use @static_pragma[I32]()

primitive \c_api\ Lib
  fun plain(): I32 => 1
  fun label(): I32 => 2
  fun pragma(): I32 => 3
  fun inline_declaration(): I32 => 4
  fun static_label(): I32 => 5
  fun static_pragma(): I32 => 6

actor Main
  new create(env: Env) =>
    var code: I32 = 0
    if @plain() != 1 then code = code + 1 end
    if @label() != 20 then code = code + 2 end
    if @pragma() != 30 then code = code + 4 end
    if @inline_declaration() != 4 then code = code + 8 end
    if @static_label() != 50 then code = code + 16 end
    if @static_pragma() != 60 then code = code + 32 end
    env.exitcode(code)
