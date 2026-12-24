"""
C functions that are private to a C file have the names or the symbols of
methods in the program's own `export.h`. That's an error, because a call could
run the C function. The functions in `definition.c` aren't private, so they
aren't part of the expected errors.
"""

use @from_inline[I32]()
use @from_internal[I32]()
use @from_label[I32]()
use @from_same_label[I32]()
use @from_static[I32]()

primitive \c_api\ Lib
  fun inline(): I32 => 0
  fun internal(): I32 => 0
  fun label(): I32 => 0
  fun same_label(): I32 => 0
  fun static(): I32 => 0
  fun definition(): I32 => 0
  fun c99(): I32 => 0

actor Main
  new create(env: Env) =>
    env.exitcode(
      @from_inline() + @from_internal() + @from_label() + @from_same_label()
        + @from_static())
