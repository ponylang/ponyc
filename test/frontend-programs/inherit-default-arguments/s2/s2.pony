use s1 = "../s1"

primitive D74D
  fun apply(): U8 => 2

trait D74S2 is s1.D74S1
  fun f(x: U8 = D74D()): U8 => x
