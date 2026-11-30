// T.m() stores this in me, inferred as T val, and builds a T literal whose
// name() calls me.name(). The literal makes one class, in T. For C, me holds
// C, so C.m().name() calls C's name() and must print "inner of C".
trait T
  fun name(): String => "T"
  fun val m(): T val =>
    let me = this
    object val is T
      fun name(): String => "inner of " + me.name()
    end
primitive C is T
  fun name(): String => "C"
actor Main
  new create(env: Env) => env.out.print(C.m().name())
