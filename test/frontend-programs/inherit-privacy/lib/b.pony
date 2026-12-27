// Do not reorder or merge: b.pony must sort alphabetically after a.pony.
primitive _P03H
  fun v(): U8 => 7
primitive P03Pub
  fun f(x: U8 = _P03H.v()): U8 => x
