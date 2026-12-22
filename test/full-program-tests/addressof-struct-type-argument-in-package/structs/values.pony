use @memcmp[I32](a: Pointer[None], b: Pointer[None], n: USize)

struct S

class Values
  let _field: Array[S] = Array[S]

  // The type of `values` has S as a type argument, and so does the type of
  // `iterator`.
  fun compare(): I32 =>
    let a: Array[S] = Array[S]
    let iterator = _field.values()
    @memcmp(addressof a.values, addressof a.values, 0)
      + @memcmp(addressof _field.values, addressof _field.values, 0)
      + @memcmp(addressof iterator.has_next, addressof iterator.has_next, 0)
