primitive _C
  fun apply(): U8 => 3

primitive PrivateC
  fun apply(): U8 => _C()
