primitive _Priv
  fun one(): U8 => 1
  fun two(): U8 => 2

trait T0[A]
  fun g(x: U8 = _Priv.one()): U8
  fun g(x: U8 = _Priv.two()): U8 iftype A <: U8
