use "../two/util"
use @sub_from_c[I64]()

primitive Sub
  fun go(x: I64): I64 => Calc.go(x) + NoExports.go(x)
  fun from_c(): I64 => @sub_from_c()
