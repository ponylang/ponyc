class val _K
  let n: U8 = 5
  new val create() => None

type PubK is _K

primitive MakeK
  fun apply(): PubK => _K
