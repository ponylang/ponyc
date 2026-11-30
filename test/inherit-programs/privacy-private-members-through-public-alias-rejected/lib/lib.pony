class val _K
  let n: U8 = 5
  let _m: U8 = 6
  new val create() => None
  fun _secret(): U8 => 9

type PubK is _K

primitive MakeK
  fun apply(): PubK => _K
