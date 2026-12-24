use @one_from_c[I64]()

primitive One
  fun from_c(): I64 => @one_from_c()

primitive \c_api\ Calc
  fun go(x: I64): I64 => x + 20
