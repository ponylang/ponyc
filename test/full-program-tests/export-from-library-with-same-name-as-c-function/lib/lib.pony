use @Calc_go[I32]()
use @lib_method_from_c[I32]()

primitive \c_api\ Calc
  fun go(): I32 => 1

primitive CFunction
  fun apply(): I32 => @Calc_go()

primitive MethodFromC
  fun apply(): I32 => @lib_method_from_c()
