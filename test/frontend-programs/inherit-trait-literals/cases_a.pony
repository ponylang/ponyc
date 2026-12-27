// Do not reorder: T003T.m must stay before T003T.q.
trait T003T
  fun m(): String => (object val is T003T end).q()
  fun q(): String =>
    var s = "a"
    s = s + "b"
    s
primitive T003Run
  fun apply(env: Env) => _P(env,
    "trait-literal-calls-later-method-reassigning-var",
    (object val is T003T end).m())

// Do not reorder: T004T.m must stay before T004T.q.
trait T004T
  fun m(): String => (object val is T004T end).q()
  fun q(): String =>
    let s = "a"
    s
primitive T004Run
  fun apply(env: Env) => _P(env,
    "trait-literal-calls-later-method-with-inferred-local",
    (object val is T004T end).m())

// Do not reorder: T005T.m must stay before T005T.q.
trait T005T
  fun m(): String => (object val is T005T end).q("a")
  fun q(s: String): String => s
primitive T005Run
  fun apply(env: Env) => _P(env,
    "trait-literal-calls-later-method-with-parameter",
    (object val is T005T end).m())

trait T035T
  fun f(x: USize): USize =>
    let a = [{(): USize => x + 1}]
    try a(0)?() else 0 end
class T035C is T035T
  new create() => None
primitive T035Run
  fun apply(env: Env) => _P(env,
    "trait-literal-capturing-lambda-in-array-literal",
    T035C.f(7).string())

trait T037P
  fun name(): String => "p"
  fun val c0(): T037P val =>
    let me = this
    object val is T037P
      fun name(): String => "c0(" + me.name() + ")"
    end
  fun val c1(): T037P val =>
    let me = this
    object val is T037P
      fun name(): String => "c1(" + me.name() + ")"
    end
  fun val c2(): T037P val =>
    let me = this
    object val is T037P
      fun name(): String => "c2(" + me.name() + ")"
    end
class val T037C is T037P
  new val create() => None
primitive T037Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-chained-literals-capturing-this",
      T037C.c0().c1().c0().name())

trait T045T[A: Any val]
  fun n(): String => "n"
  fun m(): {(): T045T[Array[A] val] val} val => {(): T045T[Array[A] val] val => object val is T045T[Array[A] val] end}
class val T045G[A: Any val] is T045T[A]
  new val create() => None
  fun m(): {(): T045T[Array[A] val] val} val => {(): T045T[Array[A] val] val => T045G[Array[A] val]}
  fun n(): String => "G"
primitive T045Run
  fun apply(env: Env) => _P(env,
    "trait-literal-growing-default-overridden-by-lambda",
    T045G[U8].m()().n())

trait T046T[A: Any val]
  fun n(): String => "n"
  fun m(): T046T[Array[A] val] val => object val is T046T[Array[A] val] end
trait T046T2[A: Any val] is T046T[A]
  fun k(): String => "k"
class val T046G[A: Any val] is T046T2[A]
  new val create() => None
  fun m(): T046T[Array[A] val] val => T046G[Array[A] val]
  fun n(): String => "G"
primitive T046Run
  fun apply(env: Env) => _P(env,
    "trait-literal-growing-default-overridden-through-sub-trait",
    T046G[U8].m().m().n())

interface T047T[A: Any val]
  fun n047(): String => "n"
  fun m047(): T047T[Array[A] val] val => object val is T047T[Array[A] val] end
class T047C
  fun n047(): String => "C"
  fun m047(): T047T[Array[U8] val] val => object val is T047T[Array[U8] val] end
primitive T047Run
  fun apply(env: Env) => let t: T047T[U8] = T047C; _P(env,
    "trait-literal-growing-interface-literal-ref-class",
    t.n047())

trait T051T[A: Any val]
  fun name(): String => "T"
  fun m(): T051T[Array[A] val] val => object val is T051T[Array[A] val] end
class T051C is T051T[U8]
primitive T051Run
  fun apply(env: Env) => _P(env,
    "trait-literal-growing-literal-from-class-called-twice",
    T051C.m().m().name())

trait T056T[A: Any val]
  fun n(): String => "n"
  fun m(): T056T[Array[A] val] val => object val is T056T[Array[A] val] end
class T056C is T056T[U8]
primitive T056Run
  fun apply(env: Env) => _P(env,
    "trait-literal-growing-literal-three-deep",
    T056C.m().m().m().n())

trait T057T[A: Any val]
  fun n(): String => "n"
  fun m(): T057T[Array[A] val] val => object val is T057T[Array[A] val] end
class T057C is T057T[U8]
  new create() => None
primitive T057Run
  fun apply(env: Env) => _P(env,
    "trait-literal-growing-literal-three-deep-class-with-constructor",
    T057C.m().m().m().n())

// Do not reorder: T058T and T058T2 must stay before T058C.
trait T058T[A: Any val]
  fun n(): String => "n"
  fun m(): T058T[Array[A] val] val => object val is T058T[Array[A] val] end
trait T058T2 is T058T[U8]
class T058C is T058T2
  new create() => None
primitive T058Run
  fun apply(env: Env) => _P(env,
    "trait-literal-growing-literal-via-subtrait-class-after-traits",
    T058C.m().m().n())

// Do not reorder: T059C must stay before T059T and T059T2.
class T059C is T059T2
  new create() => None
trait T059T[A: Any val]
  fun n(): String => "n"
  fun m(): T059T[Array[A] val] val => object val is T059T[Array[A] val] end
trait T059T2 is T059T[U8]
primitive T059Run
  fun apply(env: Env) => _P(env,
    "trait-literal-growing-literal-via-subtrait-class-before-traits",
    T059C.m().m().n())

primitive T073Name
  fun apply[X](x: X): String =>
    iftype X <: U64 then "u64" else "other" end
trait T073T
  fun get(): (U64 | None) => None
  fun label(): String => T073Name(get())
trait T073Mk
  fun mk(): T073T val => object val is T073T fun get(): U64 => 1 end
primitive T073C is T073Mk
primitive T073Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-in-other-trait-inherited-label-keeps-trait-type",
      T073C.mk().label())

trait T074Foo
  fun mk(): (U8 | None) => None
  fun f(): String =>
    var v = mk()
    let s1 = match v | let u: U8 => u.string() | None => "none" end
    v = None
    s1
  fun g(): T074Foo val => object val is T074Foo fun mk(): U8 => 3 end
class val T074C is T074Foo
  new val create() => None
primitive T074Run
  fun apply(env: Env) => _P(env,
    "trait-literal-inherited-body-reassigns-wider-value",
    T074C.f() + "|" + T074C.g().f() + "|" + T074C.g().g().f())

trait T075T
  fun name(): String => "T"
  fun m(): T075T val =>
    object val is T075T
      fun name(): String => "outer"
      fun m(): T075T val => object val is T075T fun name(): String => "inner" end
    end
class T075C is T075T
  new create() => None
primitive T075Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-inner-literal-inherits-default-building-outer",
      T075C.m().name() + " " + T075C.m().m().name() + " " + T075C.m().m().m().name())

// Do not reorder: T078Run and T078C must stay before T078M, T078T0, T078T1.
primitive T078Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-intersection-literal-inherits-trait-body-class-first",
      T078C.fa().g())
class val T078C is T078T0
  new val create() => None
primitive T078Name
  fun apply[X](x: X): String => iftype X <: T078M val then "M" else "notM" end
trait val T078M
trait T078T0
  fun val fa(): T078T1 val => object val is (T078T1 & T078M) end
trait T078T1
  fun val g(): String => T078Name(this)
