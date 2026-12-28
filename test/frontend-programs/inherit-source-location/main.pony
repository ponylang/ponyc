use l = "lib"

primitive SL03Where
  fun apply(l': SourceLoc = __loc): String =>
    l'.type_name() + "." + l'.method_name()

trait SL03T
  fun here(): String => SL03Where()

trait SL03S is SL03T

class val SL03C is SL03S
  new val create() => None

trait SL04T
  fun here(): String => __loc.type_name() + "." + __loc.method_name()

trait SL04M
  fun mk(): SL04T val => object val is SL04T end

class val SL04C is (SL04T & SL04M)
  new val create() => None

class val SL05C is l.SL05T
  new val create() => None

class val SL05D is l.SL05T
  new val create() => None

actor Main
  new create(env: Env) =>
    SL01Run(env)
    SL02Run(env)

    let o3 = object val is SL03S end
    let p3 = object val is SL03T end
    env.out.print(
      "source-location-loc-default-on-literal-of-sub-trait: named " +
      SL03C.here() + " objS " + o3.here() + " objT " + p3.here())

    let o4 = object val is SL04T end
    env.out.print(
      "source-location-loc-written-in-trait-body-names-trait: named " +
      SL04C.here() + " objlit " + o4.here() + " traitlit " +
      SL04C.mk().here())

    // Multi-case numbering shifts $N$M counters; check that SL05C, SL05D, and
    // l.SL05T report one shared anonymous `$` type name and object identity.
    let t5: l.SL05T val = SL05C
    let n_c = SL05C.mk().string()
    let n_d = SL05D.mk().string()
    let n_t = t5.mk().string()
    env.out.print(
      "source-location-type-name-of-library-trait-literal-shared: " +
      n_c.at("$").string() + " " + (n_c == n_d).string() + " " +
      (n_c == n_t).string() + " " + (SL05C.mk() is SL05D.mk()).string())
