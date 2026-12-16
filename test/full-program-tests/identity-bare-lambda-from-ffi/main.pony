use "lib:identity-bare-lambda-from-ffi-additional"

use @identitytest_one[_Fn]()
use @identitytest_two[_Fn]()
use @identitytest_one_as_other[_OtherFn]()
use @identitytest_one_as_pointer[Pointer[None]]()
use @pony_exitcode[None](code: I32)

// Two bare values are the same when they hold the same function address. All
// the bare values here come from C. This test covers bare lambda types that
// have no literal in the program, so the program must have no bare lambda
// literal whose signature satisfies these types. The parameter type keeps
// library code from having one. Each check sets one bit of the exit code.

primitive _Marker

type _Fn is @{(_Marker): I32}
type _OtherFn is @{(_Marker, U8): I32}

actor Main
  new create(env: Env) =>
    let f: _Fn = @identitytest_one()
    let f': _Fn = @identitytest_one()
    let g: _Fn = @identitytest_two()
    var code: I32 = 0

    if
      (f is f) and (f is f') and (f isnt g) and (not (f is g)) and
        ((digestof f) == (digestof f'))
    then
      code = code or 1
    end

    let t: (_Fn, U8) = (f, 1)
    let u: (_Fn, U8) = (f', 1)
    let v: (_Fn, U8) = (g, 1)
    if (t is u) and (t isnt v) then code = code or 2 end

    // In a boxed tuple.
    let bt: ((_Fn, U8) | None) = t
    let bu: ((_Fn, U8) | None) = u
    let bv: ((_Fn, U8) | None) = v
    if (bt is bu) and (bt isnt bv) and (bt is t) then code = code or 4 end

    // The same address under another bare lambda type.
    let h: _OtherFn = @identitytest_one_as_other()
    if (f is h) and (h isnt g) and ((digestof f) == (digestof h)) then
      code = code or 8
    end

    // A bare value and a pointer are never the same, even when they hold the
    // same address.
    let p: Pointer[None] = @identitytest_one_as_pointer()
    if
      (f isnt p) and (p isnt f) and (not (f is p)) and
        ((digestof p) == (digestof f))
    then
      code = code or 16
    end

    // Array compares its elements with `is`.
    let fns: Array[_Fn] = [g; f']
    if
      fns.contains(f) and (not [g].contains(f)) and
        (try fns.find(f)? == 1 else false end)
    then
      code = code or 32
    end

    @pony_exitcode(code)
