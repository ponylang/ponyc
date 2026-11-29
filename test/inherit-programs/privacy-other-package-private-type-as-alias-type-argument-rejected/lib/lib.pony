interface val HasName
  fun name(): String

primitive _H
  fun name(): String => "lib._H"

class val Wrapper[B: HasName val]
  let _b: B
  new val create(b: B) => _b = b
  fun get(): B => _b

type PubW is Wrapper[_H]

primitive MakeW
  fun apply(): PubW => Wrapper[_H](_H)
