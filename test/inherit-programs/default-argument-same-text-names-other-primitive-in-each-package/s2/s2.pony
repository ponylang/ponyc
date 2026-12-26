use s1 = "../s1"

primitive D
  fun apply(): U8 => 2

trait S2 is s1.S1
  fun f(x: U8 = D()): U8 => x
