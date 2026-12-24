// C can't call any method of a NullablePointer: is_none is a compile_intrinsic,
// apply is partial, and the others are constructors.
struct Point
  var x: U8 = 0

type \c_api\ MaybePoint is NullablePointer[Point]

actor Main
  new create(env: Env) => None
