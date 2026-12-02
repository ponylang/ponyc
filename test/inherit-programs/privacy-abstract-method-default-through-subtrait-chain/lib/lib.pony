primitive _Priv
  fun v(): U8 => 7

trait T0
  fun g(x: U8 = _Priv.v()): U8
