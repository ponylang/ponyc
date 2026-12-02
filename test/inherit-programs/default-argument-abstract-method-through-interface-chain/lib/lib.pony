primitive _Priv
  fun v(): U8 => 8

interface I0
  fun h(y: U8 = _Priv.v()): U8
