use @llabs[I64](x: I64)
use @memcmp[I32](a: Pointer[U8] tag, b: Pointer[U8] tag, size: USize)
use @qsort[None](
  data: Pointer[U8] tag,
  count: USize,
  size: USize,
  compare: @{(Pointer[U8] tag, Pointer[U8] tag): I32})

trait F01Sorter
  fun @compare(a: Pointer[U8] tag, b: Pointer[U8] tag): I32 =>
    @memcmp(a, b, 1)

  fun sort(data: String ref) =>
    @qsort(data.cpointer(), data.size(), 1, addressof this.compare)

trait F02T
  fun f(x: I64 = @llabs(-5)): I64 => x

trait F03T
  fun f(): I64 => @llabs(-5)

interface F03I
  fun h(): I64 => @llabs(-6)

trait F04T
  fun f(): {(): I64} val => {(): I64 => @llabs(-5)} val

interface F05G
  fun g(): I64

trait F05T
  fun f(): F05G val =>
    object val is F05G
      fun g(): I64 =>
        @llabs(-5)
    end

interface F06G
  fun g(): I64

trait F06T
  fun f(): F06G val =>
    object val is F06G
      let v: I64 = @llabs(-5)
      fun g(): I64 => v
    end
