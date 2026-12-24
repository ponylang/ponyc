use program = ".."
use @sub_from_c[I64](adder: program.Adder box, x: I64)

primitive Sub
  fun from_c(adder: program.Adder box, x: I64): I64 => @sub_from_c(adder, x)
