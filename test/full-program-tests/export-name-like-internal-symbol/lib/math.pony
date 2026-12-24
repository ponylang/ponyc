primitive \c_api\ Math
  fun val add(x: I64, y: I64): I64 => (x + y) * 10
  fun val val_add_www(x: I64, y: I64): I64 => x * y * 10

// The symbols that C calls have `c_api` between the type and the method.
primitive \c_api\ Bare
  fun @c_api(x: I64): I64 => x + 100
  fun go(x: I64): I64 => x + 10

primitive \c_api\ GenericBare
  fun @c_api[A: Any val](x: I64): I64 => x + 200
  fun u8_val(x: I64): I64 => x + 20
