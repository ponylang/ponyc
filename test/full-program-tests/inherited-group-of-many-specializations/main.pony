// _C takes the 17 specializations of _T's f through _N, and each must keep its
// own body.

primitive _P0
primitive _P1
primitive _P2
primitive _P3
primitive _P4
primitive _P5
primitive _P6
primitive _P7
primitive _P8
primitive _P9
primitive _P10
primitive _P11
primitive _P12
primitive _P13
primitive _P14
primitive _P15
primitive _P16

trait val _T[A: Any val]
  fun f(): U32 => 100
  fun f(): U32 iftype A <: _P0 => 0
  fun f(): U32 iftype A <: _P1 => 1
  fun f(): U32 iftype A <: _P2 => 2
  fun f(): U32 iftype A <: _P3 => 3
  fun f(): U32 iftype A <: _P4 => 4
  fun f(): U32 iftype A <: _P5 => 5
  fun f(): U32 iftype A <: _P6 => 6
  fun f(): U32 iftype A <: _P7 => 7
  fun f(): U32 iftype A <: _P8 => 8
  fun f(): U32 iftype A <: _P9 => 9
  fun f(): U32 iftype A <: _P10 => 10
  fun f(): U32 iftype A <: _P11 => 11
  fun f(): U32 iftype A <: _P12 => 12
  fun f(): U32 iftype A <: _P13 => 13
  fun f(): U32 iftype A <: _P14 => 14
  fun f(): U32 iftype A <: _P15 => 15
  fun f(): U32 iftype A <: _P16 => 16

trait val _N[A: Any val] is _T[A]

primitive _C[A: Any val] is _N[A]

actor Main
  new create(env: Env) =>
    env.out.print(_C[_P0].f().string())
    env.out.print(_C[_P8].f().string())
    env.out.print(_C[_P16].f().string())
    env.out.print(_C[U8].f().string())
