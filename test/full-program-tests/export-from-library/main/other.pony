use @other_from_c[I64]()

primitive Other
  fun from_c(): I64 => @other_from_c()

primitive \c_api\ Calc
  fun go(x: I64): I64 => x + 4000
