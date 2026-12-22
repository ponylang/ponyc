// The same package again, in another file and by another name.
use "one/util"
use again = "one/util"

primitive Second
  fun go(x: I64): I64 => Calc.go(x) + again.Calc.go(x)
