use "../p"

class C

primitive CallA
  fun apply(): String =>
    P.f[C box, C ref](C)
