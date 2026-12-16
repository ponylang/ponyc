use @pony_exitcode[None](code: I32)

// A bare element of a boxed tuple is never the same as a value of an abstract
// type at the same index of another tuple. Here that value is a boxed tuple,
// a number or an object. Each check sets one bit of the exit code.

type _Boxed is ((@{(): I32}, U8) | (Any val, U8))

actor Main
  new create(env: Env) =>
    let f: @{(): I32} = @{(): I32 => 1}
    let bf: _Boxed = (f, U8(1))
    let with_tuple: (Any val, U8) = ((U8(1), U8(2)), 1)
    let with_number: (Any val, U8) = (U64(1), 1)
    let with_small_number: (Any val, U8) = (U32(1), 1)
    let with_object: (Any val, U8) = ("s", 1)
    var code: I32 = 0

    if (with_tuple isnt bf) and (bf isnt with_tuple) then code = code or 1 end
    if
      (with_number isnt bf) and (bf isnt with_number) and
        (with_small_number isnt bf) and (bf isnt with_small_number)
    then
      code = code or 2
    end
    if (with_object isnt bf) and (bf isnt with_object) then code = code or 4 end

    let boxed_tuple: _Boxed = with_tuple
    if (boxed_tuple isnt bf) and (bf isnt boxed_tuple) then code = code or 8 end
    if with_tuple is boxed_tuple then code = code or 16 end

    @pony_exitcode(code)
