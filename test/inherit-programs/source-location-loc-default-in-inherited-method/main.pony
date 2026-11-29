// T.here calls Where, whose argument defaults to __loc. The call is written in
// T, so the location names T.here at line 8 whether here() is called on class
// C, on an object literal written in Main, or on one written in M.mk.
primitive Where
  fun apply(l: SourceLoc = __loc): String =>
    l.type_name() + "." + l.method_name() + ":" + l.line().string()
trait T
  fun here(): String => Where()
trait M
  fun mk(): T val => object val is T end
class val C is (T & M)
  new val create() => None
actor Main
  new create(env: Env) =>
    let o = object val is T end
    env.out.print("named " + C.here())
    env.out.print("objlit " + o.here())
    env.out.print("traitlit " + C.mk().here())
    env.out.print("depth2 " + C.mk().here())
