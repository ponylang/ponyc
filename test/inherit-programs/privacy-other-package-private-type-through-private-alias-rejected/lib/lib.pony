primitive _H
  fun name(): String => "lib._H"

type _PrivH is _H

primitive MakeH
  fun apply(): _PrivH => _H
