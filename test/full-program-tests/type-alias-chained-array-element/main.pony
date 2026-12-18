// Regression test for ponylang/ponyc#5195: an Array whose element type is a
// chained type alias of a tuple. The program has to compile and run.

use @pony_exitcode[None](code: I32)

type _Pair is (U64, U64)
type _Middle is _Pair

actor Main
  new create(env: Env) =>
    let arr: Array[_Middle] = [(U64(1), U64(2)); (U64(3), U64(4))]
    try
      let first = arr(0)?
      let second = arr(1)?
      if ((first._1 + first._2) == 3) and ((second._1 + second._2) == 7) then
        @pony_exitcode(1)
      end
    else
      // Unreachable: arr(0) and arr(1) cannot fail on a 2-element array.
      // Use a distinct exit code so the test fails visibly if it ever does.
      @pony_exitcode(2)
    end
