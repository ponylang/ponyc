primitive _Priv
  fun v(): U8 => 7
  fun _w(): U8 => 8

trait T0
  fun g(x: U8 = _Priv.v()): U8

trait T1
  fun p(x: U8 = _Priv.v()): U8 => x
  fun q(x: U8 = _Priv._w()): U8 => x
