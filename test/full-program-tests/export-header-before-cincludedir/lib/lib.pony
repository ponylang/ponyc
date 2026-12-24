use @lib_from_c[I64]()

primitive Lib
  fun from_c(): I64 => @lib_from_c()

primitive \c_api\ Calc
  fun go(x: I64): I64 => x + 20
