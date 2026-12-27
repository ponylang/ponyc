primitive _P02H
  fun v(): U8 => 7
primitive P02Pub
  fun f(x: U8 = _P02H.v()): U8 => x
