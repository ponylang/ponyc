// With an empty format, printf prints nothing and returns 0.
use @printf[I32](fmt: Pointer[U8] tag, ...)

struct S

class Values
  let _field: Array[S] = Array[S]

  // The type of `values` has S as a type argument, and so does the type of
  // `iterator`.
  fun pass_to_c(): I32 =>
    let a: Array[S] = Array[S]
    let iterator = _field.values()
    @printf("".cstring(), addressof a.values, addressof _field.values,
      addressof iterator.has_next)

struct Generic[A]

// The type of `values` has the type parameter of this class in it.
class GenericValues[A]
  fun pass_to_c(): I32 =>
    let a: Array[Generic[A]] = Array[Generic[A]]
    @printf("".cstring(), addressof a.values)
