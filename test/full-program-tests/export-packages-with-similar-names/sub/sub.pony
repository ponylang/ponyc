use util_two = "../two/util"

primitive Sub
  fun go(x: I64): I64 => util_two.Calc.go(x) + NoExports.go(x)
