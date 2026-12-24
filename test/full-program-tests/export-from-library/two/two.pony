use one = "../one"
use @two_from_c[I64]()

primitive Two
  fun from_c(): I64 => @two_from_c()

primitive \c_api\ Calc
  fun go(x: I64): I64 => x + 300

// The type is from another package, but this package exports it.
type \c_api\ OneCalc is one.Calc
