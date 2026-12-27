primitive T084Name
  fun apply[X](x: X): String => iftype X <: U64 then "u64" else "other" end

trait T084T
  fun take(n: U8 = 0, f: {(Any val): String} val = {(x) => "d"}): String => f(U64(1))
  fun go(): String => take(where f = {(x) => T084Name[None](None) + T084Name(x)})

class T084C is T084T
  fun take(n: U8 = 0, f: {(U64): String} val = {(x) => "d"}): String => f(1)

class T084D is T084T

primitive T084Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-lambda-param-inferred-from-named-argument",
      T084C.go() + " " + T084D.go())

primitive T085Name
  fun apply[X](x: X): String => iftype X <: U64 then "u64" else "other" end

// Do not reorder: T085C and T085D must stay before T085T.
class T085C is T085T
  fun take(f: {(U64): String} val): String => f(1)

class T085D is T085T

trait T085T
  fun take(f: {(Any val): String} val): String => f(U64(1))
  fun go(): String => take({(x) => T085Name[None](None) + T085Name(x)})

primitive T085Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-lambda-param-inferred-from-trait-class-first",
      T085C.go() + " " + T085D.go())

primitive T086Name
  fun apply[X](x: X): String => iftype X <: U64 then "u64" else "other" end

// Do not reorder: T086T must stay before T086C and T086D.
trait T086T
  fun take(f: {(Any val): String} val): String => f(U64(1))
  fun go(): String => take({(x) => T086Name[None](None) + T086Name(x)})

class T086C is T086T
  fun take(f: {(U64): String} val): String => f(1)

class T086D is T086T

primitive T086Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-lambda-param-inferred-from-trait-method",
      T086C.go() + " " + T086D.go())

primitive T087Name
  fun apply[X](x: X): String => iftype X <: U64 then "u64" else "other" end

trait T087T
  fun take(): {(U64): String} val => {(x) => "t"}
  fun go(): String =>
    var f = take()
    f = {(x) => T087Name(x)}
    f(U64(1))

class T087C is T087T
  fun take(): {(Any val): String} val => {(x) => "c"}

class T087D is T087T

primitive T087Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-lambda-typed-from-local-inferred-from-trait",
      T087C.go() + " " + T087D.go())

trait T088T
  fun run(f: {(U8): U8} val): U64
  fun go(): U64 => run({(x) => x + 1})
class T088C is T088T
  new create() => None
  fun run(f: {(U8): Any val} val): U64 => match f(255) | let u: U8 => u.u64() + 1000 else 7 end
class T088D is T088T
  new create() => None
  fun run(f: {(U8): U8} val): U64 => f(255).u64()
primitive T088Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-lambda-typed-from-override-returning-any",
      T088C.go().string())
    _P(env,
      "trait-literal-lambda-typed-from-override-returning-any",
      T088D.go().string())

trait T089T
  fun run(f: {(U8): String} val): String
  fun go(): String => run({(x) => x.string()})
class T089C is T089T
  new create() => None
  fun run(f: {(U8): String} val): String => "C:" + f(3)
class T089D is T089T
  new create() => None
  fun run(f: {(U8 val): String val} val): String => "D:" + f(4)
primitive T089Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-lambda-typed-from-override-with-explicit-caps",
      T089C.go())
    _P(env,
      "trait-literal-lambda-typed-from-override-with-explicit-caps",
      T089D.go())

trait T090T
  fun run(f: {(U8): String} val): String
  fun go(): String => run({(x) => x.string()})
class T090C is T090T
  new create() => None
  fun run(f: {(U8): Stringable} val): String => "C:" + f(3).string()
class T090D is T090T
  new create() => None
  fun run(f: {(U8): String} val): String => "D:" + f(4)
primitive T090Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-lambda-typed-from-override-with-wider-result",
      T090C.go())
    _P(env,
      "trait-literal-lambda-typed-from-override-with-wider-result",
      T090D.go())

trait T091V
  fun v(): String => "v"
trait T091U
  fun hello(): String => (object val is T091V end).v()
trait T091T
  fun mk(): T091U val => object val is T091U end
class T091C is T091T
  new create() => None
primitive T091Run
  fun apply(env: Env) => _P(env,
    "trait-literal-literal-inside-another-trait-literal",
    T091C.mk().hello())

trait T092T
  fun m(): T092T val => object val is T092T end
  fun n(): String => "n"
primitive T092Run
  fun apply(env: Env) =>
    let t: T092T val = object val is T092T end
    _P(env,
      "trait-literal-literal-of-own-trait-called-from-object-literal",
      t.m().m().n())

trait T093T
  fun name(): String => "T"
  fun mk(): T093U val => object val is T093U end
trait T093U is T093T
  fun hello(): String => "hello " + name()
class T093C is T093T
  new create() => None
  fun name(): String => "C"
primitive T093Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-literal-of-subtrait-keeps-trait-default",
      T093C.mk().hello())
    _P(env,
      "trait-literal-literal-of-subtrait-keeps-trait-default",
      T093C.mk().mk().mk().hello())

trait T094T
  fun name(): String => "T"
  fun mk(): T094T val => object val is T094T fun name(): String => "lit" end
class T094C is T094T
  new create() => None
primitive T094Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-literal-override-kept-through-repeated-calls",
      T094C.mk().mk().mk().name())

trait T095T
  fun m(): T095T val => object val is T095T end
  fun n(): String => "n"
class T095C is T095T
primitive T095Run
  fun apply(env: Env) => _P(env,
    "trait-literal-literal-provides-its-own-trait",
    T095C.m().n())

// Do not reorder: T106T must stay before T106U.
trait T106T[A: Any val]
  fun n(): String => "T"
  fun a(): T106U[A] val => object val is T106U[A] end
  fun b(): T106T[Array[A] val] val => object val is T106T[Array[A] val] end
trait T106U[B: Any val]
  fun n(): String => "U"
  fun k(): T106T[B] val => object val is T106T[B] end
class T106C is T106T[U8]
  new create() => None
primitive T106Run
  fun apply(env: Env) => _P(env,
    "trait-literal-mutual-traits-growing-t-before-u",
    T106C.a().k().b().n())

// Do not reorder: T107U must stay before T107T.
trait T107U[B: Any val]
  fun n(): String => "U"
  fun k(): T107T[B] val => object val is T107T[B] end
trait T107T[A: Any val]
  fun n(): String => "T"
  fun a(): T107U[A] val => object val is T107U[A] end
  fun b(): T107T[Array[A] val] val => object val is T107T[Array[A] val] end
class T107C is T107T[U8]
  new create() => None
primitive T107Run
  fun apply(env: Env) => _P(env,
    "trait-literal-mutual-traits-growing-u-before-t",
    T107C.a().k().b().n())

trait T110T0
  fun fa(): T110T1 ref =>
    object ref is T110T1
      fun get(): U64 => 1
    end
trait T110T1
  fun get(): (U64 | None) => None
  fun fa(): T110T2 ref =>
    var v = get()
    v = None
    object ref is T110T2 end
trait T110T2
  fun name(): String => "t2"
class T110C is T110T0
primitive T110Run
  fun apply(env: Env) => _P(env,
    "trait-literal-nested-inherited-body-keeps-trait-types",
    T110C.fa().fa().name())

trait T115T
  fun f(): USize =>
    let a = [object let n: USize = 7 fun apply(): USize => n end]
    try a(0)?.apply() else 0 end
class T115C is T115T
  new create() => None
primitive T115Run
  fun apply(env: Env) => _P(env,
    "trait-literal-object-with-field-in-array-literal",
    T115C.f().string())

trait T116T[A: Stringable val]
  fun q(a: A): String => a.string()
  fun m(): String => (object val is T116T[U8] end).q(3)
primitive T116Run
  fun apply(env: Env) => _P(env,
    "trait-literal-other-instantiation-of-own-trait-in-trait-method",
    (object val is T116T[String] end).m())

primitive T117Name
  fun apply[X](x: X): String =>
    iftype X <: U64 then "u64" else "other" end
trait T117T
  fun get(): (U64 | None) => None
  fun label(): String => T117Name(get())
  fun mk(): T117T val => object val is T117T fun get(): U64 => 1 end
class val T117C is T117T
  new val create() => None
primitive T117Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-overrides-get-inherited-label-keeps-trait-type",
      T117C.mk().label() + "|" + T117C.mk().mk().label())

trait T118T[A: Any val]
  fun n(): String => "n"
  fun m1(): T118T[Array[A] val] val =>
    object val is T118T[Array[A] val]
      fun m1(): T118T[Array[Array[A] val] val] val => error_free()
      fun m2(): T118T[Array[A] val] val => this
      fun error_free(): T118T[Array[Array[A] val] val] val => T118P[Array[Array[A] val] val]
    end
  fun m2(): T118T[A] val => object val is T118T[A] end
primitive T118P[B: Any val] is T118T[B]
class T118C is T118T[U8]
  new create() => None
primitive T118Run
  fun apply(env: Env) => _P(env,
    "trait-literal-overrides-trait-methods-that-build-literals",
    T118C.m1().m1().n() + T118C.m2().m1().n())

// Do not reorder: T119T.q must stay before T119T.m.
trait T119T
  fun q(s: String): String => s
  fun m(): String => (object val is T119T end).q("a")
primitive T119Run
  fun apply(env: Env) => _P(env,
    "trait-literal-own-trait-literal-calls-earlier-method",
    (object val is T119T end).m())

trait T121T[A: Any val]
  fun n(): String => "n"
  fun m(): T121T[Array[A] val] val => object val is T121T[Array[A] val] end
primitive T121Run
  fun apply(env: Env) =>
    let o = object val is T121T[U8] end
    _P(env,
      "trait-literal-polymorphic-recursion-called-on-object-literal",
      o.m().m().n())

trait T124T[A: Any val]
  fun n(): String => "n"
  fun m(): T124T[Array[A] val] val => object val is T124T[Array[A] val] end
primitive T124K
  fun mk(): T124T[U8] val => object val is T124T[U8] end
primitive T124Run
  fun apply(env: Env) => _P(env,
    "trait-literal-polymorphic-recursion-literal-made-by-primitive",
    T124K.mk().n())

trait T125T[A: Any val]
  fun n(): String => "n"
  fun m(): T125T[Array[A] val] val => object val is T125T[Array[A] val] end
class val T125G[A: Any val] is T125T[A]
  new val create() => None
  fun m(): T125T[Array[A] val] val => T125G[Array[A] val]
  fun n(): String => "G"
primitive T125K
  fun mk(): T125T[U8] val => object val is T125T[U8] fun m(): T125T[Array[U8] val] val => T125G[Array[U8] val] end
primitive T125Run
  fun apply(env: Env) => _P(env,
    "trait-literal-polymorphic-recursion-literal-override-to-class",
    T125K.mk().m().m().n())

trait T126T[A: Any val]
  fun n(): String => "n"
  fun m(): T126T[Array[A] val] val => object val is T126T[Array[A] val] end
primitive T126Run
  fun apply(env: Env) =>
    let o = object val is T126T[U8] end
    _P(env,
      "trait-literal-polymorphic-recursion-method-never-called",
      o.n())

class val T127P[A: Any val]
  new val create() => None
  fun m(): T127P[Array[A] val] val => T127P[Array[A] val]
  fun n(): String => "n"
primitive T127Run
  fun apply(env: Env) => _P(env,
    "trait-literal-polymorphic-recursion-named-class-control",
    T127P[U8].m().m().m().n())

trait T128T[A: Any val]
  fun n(): String => "n"
  fun m(): T128T[Array[A] val] val => object val is T128T[Array[A] val] end

class val T128G[A: Any val] is T128T[A]
  new val create() => None
  fun m(): T128T[Array[A] val] val => T128G[Array[A] val]
  fun n(): String => "G"

primitive T128Run
  fun apply(env: Env) => _P(env,
    "trait-literal-polymorphic-recursion-overridden-by-named-class",
    T128G[U8].m().m().n())

trait T129T[A: Any val]
  fun n(): String => "n"
  fun m(): T129T[Array[A] val] val => object val is T129T[Array[A] val] end
primitive T129K
  fun mk(): T129T[U8] val => object val is T129T[U8] end
primitive T129Run
  fun apply(env: Env) => _P(env,
    "trait-literal-polymorphic-recursion-primitive-literal-three-levels",
    T129K.mk().m().m().m().n())

trait T130T[A: Any val]
  fun n(): String => "n"
  fun m(): T130T[Array[A] val] val => object val is T130T[Array[A] val] end
trait T130Maker
  fun mk(): T130T[U8] val => object val is T130T[U8] end
class T130C is T130Maker
  new create() => None
primitive T130Run
  fun apply(env: Env) => _P(env,
    "trait-literal-polymorphic-recursion-started-from-other-trait",
    T130C.mk().m().m().n())

// Do not reorder: T133Mk, T133Make, T133Run must stay before T133Defines.
trait T133Mk
  fun apply(): T133Defines val =>
    object is (T133Defines & T133Marker) end
primitive T133Make is T133Mk
primitive T133Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-provides-intersection-of-traits",
      T133Make().show(6))
trait T133Defines
  fun show(t: U8): String => "<" + t.string() + ">"
trait T133Marker

trait T134U[B: Any val]
  fun n(): String => "u"
trait T134T[A: Any val]
  fun m(): T134U[Array[A] val] val => object val is T134U[Array[A] val] end
class val T134C is T134T[U8]
  new val create() => None
primitive T134Run
  fun apply(env: Env) => _P(env,
    "trait-literal-provides-other-trait-with-growing-argument",
    T134C.m().n())

trait T143Shape
  fun name(): String => "base"
  fun a(): T143Shape val => object val is T143Shape fun name(): String => "a" end
  fun b(): T143Shape val => object val is T143Shape fun name(): String => "b" end
  fun c(): T143Shape val => object val is T143Shape fun name(): String => "c" end
  fun d(): T143Shape val => object val is T143Shape fun name(): String => "d" end
  fun e(): T143Shape val => object val is T143Shape fun name(): String => "e" end
  fun f(): T143Shape val => object val is T143Shape fun name(): String => "f" end

class T143Box is T143Shape
  new create() => None

primitive T143Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-six-literals-chained-through-one-trait",
      T143Box.a().b().c().d().e().f().name())

interface val T144N
  fun name144(): String
trait T144T
  fun name144(): String => "T"
  fun m(): T144T val => object val is T144T fun name144(): String => "anon" end
  fun val w(): T144N =>
    let me = this
    object val fun name144(): String => "w of " + me.name144() end
primitive T144C is T144T
  fun name144(): String => "C"
primitive T144Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-structural-literal-capturing-this-at-each-level",
      T144C.w().name144())
    _P(env,
      "trait-literal-structural-literal-capturing-this-at-each-level",
      T144C.m().w().name144())

primitive T146Name
  fun apply[X](x: X): String =>
    iftype X <: U64 then "u64" else "other" end

trait T146T[A: Any val]
  fun get(): (U64 | None) => None
  fun label(): String => "leaf"
  fun m(): T146T[Array[A] val] val =>
    let v = get()
    object val is T146T2[Array[A] val]
      fun label(): String => T146Name(v)
    end

trait T146T2[A: Any val] is T146T[A]
  fun m(): T146T[Array[A] val] val => T146Leaf[Array[A] val]

class val T146Leaf[A: Any val] is T146T[A]
  new val create() => None

class val T146C is T146T[U8]
  new val create() => None
  fun get(): U64 => 1

primitive T146Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-subtrait-literal-overrides-method-with-named-class",
      T146C.m().label() + "|" + T146C.m().m().label())

class val T150W1[X: Any val]
class val T150W2[X: Any val]
class val T150W3[X: Any val]
trait T150T[A: Any val]
  fun n(): String => "n"
  fun m1(): T150T[T150W1[A]] val => object val is T150T[T150W1[A]] end
  fun m2(): T150T[T150W2[A]] val => object val is T150T[T150W2[A]] end
  fun m3(): T150T[T150W3[A]] val => object val is T150T[T150W3[A]] end
primitive T150Run
  fun apply(env: Env) => let o = object val is T150T[U8] end
    _P(env,
      "trait-literal-three-wrapping-literals-from-object-literal",
      o.n() + o.m1().n() + o.m2().m3().n())

trait T151T
  fun name(): String => "T"
  fun m(): T151U val => object val is T151U end
trait T151U
  fun name(): String => "U"
  fun k(): T151T val => object val is T151T end
class T151C is T151T
primitive T151Run
  fun apply(env: Env) => _P(env,
    "trait-literal-traits-build-each-other-from-class",
    T151C.m().k().m().name())

trait T152U
  fun k(): Any val => object val is T152T[Array[U8] val] end
  fun un(): String => "u"
trait T152T[A: Any val]
  fun m(): Any val => object val is T152U end
  fun tn(): String => "t"
class val T152C is T152T[U16]
  new val create() => None
primitive T152Run
  fun apply(env: Env) =>
    match T152C.m()
    | let u: T152U val =>
      _P(env,
        "trait-literal-traits-build-each-other-returned-as-any",
        u.un())
      match u.k()
      | let t: T152T[Array[U8] val] val => _P(env,
        "trait-literal-traits-build-each-other-returned-as-any",
        t.tn())
      end
    end

// Do not reorder: T158C and T158Run must stay before T158T.
class T158C is T158T
primitive T158Run
  fun apply(env: Env) =>
    (let a, let b) = T158C.m()
    _P(env,
      "trait-literal-two-literals-in-one-method-class-before-trait",
      a.name() + b.name())
trait T158T
  fun name(): String => "T"
  fun m(): (T158T val, T158T val) => (object val is T158T end, object val is T158T end)

// Do not reorder: T159T must stay before T159C.
trait T159T
  fun name(): String => "T"
  fun m(): (T159T val, T159T val) => (object val is T159T end, object val is T159T end)
class T159C is T159T
primitive T159Run
  fun apply(env: Env) =>
    (let a, let b) = T159C.m()
    _P(env,
      "trait-literal-two-literals-in-one-method-trait-before-class",
      a.name() + b.name())

trait T169T[A: Any val]
  fun n(): String => "n"
  fun m(): T169T[(A | U8)] val => object val is T169T[(A | U8)] end
class T169C is T169T[String]
  new create() => None
primitive T169Run
  fun apply(env: Env) => _P(env,
    "trait-literal-union-repeating-member-does-not-grow",
    T169C.m().m().m().n())

trait T170T[A: Any val]
  fun n(): String => "n"
  fun m(): T170T[(A | None)] val => object val is T170T[(A | None)] end
class T170C is T170T[None]
  new create() => None
primitive T170Run
  fun apply(env: Env) => _P(env,
    "trait-literal-union-with-none-on-none-does-not-grow",
    T170C.m().m().m().n())

trait T173T[A: Any val]
  fun n(): String => "n"
  fun m(): T173T[Array[A] val] val => object val is T173T[Array[A] val] end
  fun p(): T173T[Array[A] val] val => object val is T173T[Array[A] val] end
class val T173C is T173T[U8]
  new val create() => None
  fun m(): T173T[Array[U8] val] val => object val is T173T[Array[U8] val] fun n(): String => "C" end
  fun n(): String => "C"
primitive T173Run
  fun apply(env: Env) => _P(env,
    "trait-literal-uses-trait-method-not-class-override",
    T173C.p().m().n())
