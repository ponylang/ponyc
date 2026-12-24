use @Calc_go[I32]()

primitive \c_api\ Calc
  fun go(): I32 => 1

primitive CFunction
  fun apply(): I32 => @Calc_go()
