use @memcmp[I32](a: Pointer[U8] tag, b: Pointer[U8] tag, size: USize)
use @qsort[None](
  data: Pointer[U8] tag,
  count: USize,
  size: USize,
  compare: @{(Pointer[U8] tag, Pointer[U8] tag): I32})

trait Sorter
  fun @compare(a: Pointer[U8] tag, b: Pointer[U8] tag): I32 =>
    @memcmp(a, b, 1)

  fun sort(data: String ref) =>
    @qsort(data.cpointer(), data.size(), 1, addressof this.compare)
