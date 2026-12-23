// C calls Pony methods whose arguments don't all fit in registers.
use "lib:c-callback-many-arguments-additional"

use @codegentest_many_ints[I64](self: Any tag, cb: Pointer[None])
use @codegentest_many_small[I64](self: Any tag, cb: Pointer[None])
use @codegentest_many_floats[I64](self: Any tag, cb: Pointer[None])
use @codegentest_many_mixed[I64](self: Any tag, cb: Pointer[None])
use @pony_exitcode[None](code: I32)

trait val Ints
  fun ints(a: I64, b: I64, c: I64, d: I64, e: I64, f: I64, g: I64, h: I64,
    i: I64, j: I64, k: I64, l: I64): I64

class val Sub is Ints
  // With the receiver, h is argument 9.
  fun ints(a: I64, b: I64, c: I64, d: I64, e: I64, f: I64, g: I64, h: I64,
    i: I64, j: I64, k: I64, l: I64): I64
  =>
    if (a + b + c + d + e + f + g) != 28 then return -1 end
    ((h - i) * 100) + ((j - k) * 10) + l

  fun small(a: I64, b: I64, c: I64, d: I64, e: I64, f: I64, g: I64, h: I8,
    i: U8, j: I16, k: Bool): I8
  =>
    if (a + b + c + d + e + f + g) != 28 then return -1 end
    if (h == -3) and (i == 200) and (j == -300) and k then -7 else -1 end

  fun floats(a: F64, b: F64, c: F64, d: F64, e: F64, f: F64, g: F64, h: F64,
    i: F64, j: F64, k: F32): F64
  =>
    if (a + b + c + d + e + f + g + h) != 36 then return -1 end
    ((i - j) * 100) + k.f64()

  fun mixed(a: I64, b: F64, c: I64, d: F64, e: I64, f: F64, g: I64, h: F64,
    i: I64, j: F64, k: I64, l: F64, m: I64, n: F64, o: I64, p: F64, q: I64,
    r: F64, s: I64): I64
  =>
    if (a + c + e + g + i + k + m) != 28 then return -1 end
    if (b + d + f + h + j + l + n + p) != 36 then return -1 end
    ((o - q) * 100) + ((s - r.i64()) * 10)

class val Other is Ints
  fun ints(a: I64, b: I64, c: I64, d: I64, e: I64, f: I64, g: I64, h: I64,
    i: I64, j: I64, k: I64, l: I64): I64
  =>
    (((h - i) * 100) + ((j - k) * 10) + l) + 1000

actor Main
  new create(env: Env) =>
    let sub: Sub = Sub

    if @codegentest_many_ints(sub, addressof sub.ints) != 723 then
      @pony_exitcode(1)
    elseif by_trait(sub) != 723 then
      @pony_exitcode(2)
    elseif by_trait(Other) != 1723 then
      @pony_exitcode(3)
    elseif @codegentest_many_small(sub, addressof sub.small) != -7 then
      @pony_exitcode(4)
    elseif @codegentest_many_floats(sub, addressof sub.floats) != 702 then
      @pony_exitcode(5)
    elseif @codegentest_many_mixed(sub, addressof sub.mixed) != 720 then
      @pony_exitcode(6)
    end

  fun by_trait(t: Ints): I64 =>
    @codegentest_many_ints(t, addressof t.ints)
