primitive _H
  fun name(): String => "lib._H"

primitive _J
  fun name(): String => "lib._J"

type _Inner is _H
type PubChain is _Inner
type PubTuple is (_J, U8)

primitive MakeH
  fun apply(): PubChain => _H

primitive MakeJ
  fun apply(): PubTuple => (_J, 1)
