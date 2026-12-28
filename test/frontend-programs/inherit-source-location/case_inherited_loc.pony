// Do not edit lines above SL02T.here: expected-stdout.txt checks __loc line 6.
primitive SL02Where
  fun apply(l: SourceLoc = __loc): String =>
    l.type_name() + "." + l.method_name() + ":" + l.line().string()
trait SL02T
  fun here(): String => SL02Where()
trait SL02M
  fun mk(): SL02T val => object val is SL02T end
class val SL02C is (SL02T & SL02M)
  new val create() => None

primitive SL02Run
  fun apply(env: Env) =>
    let o = object val is SL02T end
    env.out.print(
      "source-location-loc-default-in-inherited-method: named " + SL02C.here() +
      " objlit " + o.here() + " traitlit " + SL02C.mk().here() + " depth2 " +
      SL02C.mk().here())
