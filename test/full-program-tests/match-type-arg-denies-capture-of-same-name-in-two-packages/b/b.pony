use "../p"

class C

primitive CallB
  fun apply(): String =>
    P.f[C box, C ref](C)
