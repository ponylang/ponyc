trait D31T
  fun p(f: {(): String} val = {(): String => "x"} val): String => f()
class D31C is D31T
primitive D31Run
  fun apply(env: Env) => _P(env,
    "default-argument-lambda-default-inherited-by-class",
    D31C.p())

trait D32T[A: Stringable val]
  fun show(a: A, f: {(A): String} val = {(x: A): String => "x:" + x.string()}): String =>
    f(a)

primitive D32P[A: Stringable val] is D32T[A]

primitive D32Run
  fun apply(env: Env) =>
    _P(env,
      "default-argument-lambda-on-type-param-generic-inheritor",
      D32P[U8].show(1))

primitive D33Walk
  fun apply(n: U8, k: {(U8): U8} val = {(x: U8): U8 => if x == 0 then 0 else 1 + D33Walk(x - 1) end}): U8 =>
    k(n)
primitive D33Run
  fun apply(env: Env) => _P(env,
    "default-argument-lambda-recurses-through-own-default-primitive",
    D33Walk(5).string())

trait D34Walker
  fun walk(n: U8, k: {(U8): U8} val = {(x: U8): U8 => if x == 0 then 0 else 1 + D34C.walk(x - 1) end}): U8 =>
    k(n)
primitive D34C is D34Walker
primitive D34Run
  fun apply(env: Env) => _P(env,
    "default-argument-lambda-recurses-through-own-default-trait",
    D34C.walk(5).string())

trait D37T[A: Stringable val]
  fun show(a: A, f: {(A): String} val = {(x: A): String => "x:" + x.string()}): String =>
    f(a)

class D37C is D37T[U8]

primitive D37Run
  fun apply(env: Env) =>
    _P(env,
      "default-argument-lambda-using-trait-type-parameter-called",
      D37C.show(1))

trait D38T[A: Stringable val]
  fun show(a: A, f: {(A): String} val = {(x: A): String => "x:" + x.string()}): String =>
    f(a)

class D38C is D38T[U8]

primitive D38Run
  fun apply(env: Env) =>
    let t: D38T[U8] = D38C
    _P(env,
      "default-argument-lambda-using-trait-type-parameter-via-trait",
      t.show(1))

trait D39Named
  fun name(): String
primitive D39P
  fun f(x: D39Named val = object val is D39Named fun name(): String => "d" + D39P.g() end): String => x.name()
  fun g(): String => "g"
  fun h(x: D39Named val = object val is D39Named fun name(): String => if false then D39P.h() else "e" end end): String => x.name()
primitive D39Run
  fun apply(env: Env) => _P(env,
    "default-argument-literal-body-calls-same-method",
    D39P.f() + D39P.h())

primitive D40Run
  fun apply(env: Env) =>
    let t: D40T val = D40C
    _P(env,
      "default-argument-literal-calls-back-class-through-trait-type",
      t.m())
class val D40C is D40T
trait D40T
  fun name(): String => "t"
  fun m(x: D40S val = object val is D40S fun name(): String => "lit" end): String => x.name()
trait D40S
  fun name(): String
  fun k(): String => D40C.m()

trait D41T
  fun m(): String => (object val is D41T end).p()
  fun p(x: String = (object val fun n(): String => "o" end).n()): String => x
class D41C is D41T
  new create() => None
primitive D41Run
  fun apply(env: Env) =>
    _P(env,
      "default-argument-literal-default-called-in-trait-and-directly",
      D41C.m() + D41C.p())

interface val D42S
  fun s(): String
trait D42T
  fun f(x: D42S = object val fun s(): String => "lit" end): String => x.s()
class D42C is D42T
  new create() => None
primitive D42Run
  fun apply(env: Env) =>
    let t: D42T = D42C
    _P(env,
      "default-argument-literal-default-called-through-trait",
      t.f())

interface val D43S
  fun s(): String
trait D43T
  fun f(x: D43S = object val fun s(): String => "lit" end): String => x.s()
class D43C is D43T
  new create() => None
primitive D43Run
  fun apply(env: Env) =>
    _P(env,
      "default-argument-literal-default-called-twice-on-class",
      D43C.f()); _P(env,
      "default-argument-literal-default-called-twice-on-class",
      D43C.f())

trait D44T1
  fun m(): String =>
    let o = object ref is D44T2 end
    o.h()
  fun z(): Any val => object val end
trait D44T2 is D44T1
  fun h(x: Any val = object val end): String => "h"
class D44C is D44T2
primitive D44Run
  fun apply(env: Env) => _P(env,
    "default-argument-literal-default-on-subtrait-literal",
    D44C.m())

// Do not reorder: D45T.m must stay before D45T.h.
trait D45T
  fun name(): String => "t"
  fun m(): String =>
    let o = object ref is D45T end
    o.h()
  fun h(x: Any val = object val fun s(): String => "d" end): String => "h"
class D45C is D45T
primitive D45Run
  fun apply(env: Env) => _P(env,
    "default-argument-literal-default-on-trait-literal-callee-after-caller",
    D45C.m())

// Do not reorder: D46T.h must stay before D46T.m.
trait D46T
  fun h(x: Any val = object val fun s(): String => "d" end): String => "h"
  fun name(): String => "t"
  fun m(): String =>
    let o = object ref is D46T end
    o.h()
class D46C is D46T
primitive D46Run
  fun apply(env: Env) => _P(env,
    "default-argument-literal-default-on-trait-literal-callee-before-caller",
    D46C.m())

interface val D47S
  fun s(): String
trait D47T
  fun f(x: D47S = object val fun s(): String => "lit" end): String => x.s()
class D47C is D47T
  new create() => None
primitive D47Run
  fun apply(env: Env) =>
    let t: D47T = D47C
    _P(env,
      "default-argument-literal-default-through-trait-and-class",
      t.f())
    _P(env,
      "default-argument-literal-default-through-trait-and-class",
      D47C.f())

trait D48U[B: Any val]
  fun h(x: Any val = object val is D48T[B] end): String => "h"

trait D48T[A: Any val]
  fun m(u: D48U[Array[A] val] val): String => u.h()
  fun n(): String => "T"

primitive D48UP[B: Any val] is D48U[B]

class val D48C is D48T[U8]
  new val create() => None

primitive D48Run
  fun apply(env: Env) =>
    _P(env,
      "default-argument-literal-grows-type-argument",
      D48C.m(D48UP[Array[U8] val]) + D48C.n())

interface D49Named
  fun name(): String
trait D49V[A: Any val]
  fun f(x: D49Named val = object val fun name(): String => iftype A <: U8 then "u8" else "other" end end): String => x.name()
class D49C is D49V[U8]
  new create() => None
primitive D49Run
  fun apply(env: Env) =>
    let v: D49V[U8] = D49C
    _P(env,
      "default-argument-literal-iftype-on-trait-type-parameter",
      D49C.f() + " " + v.f())

// Do not reorder: D50Run and D50C must stay before D50T.
primitive D50Run
  fun apply(env: Env) => _P(env,
    "default-argument-literal-ignores-class-override-class-first",
    D50C.f())
class D50C is D50T
  fun name(): String => "C"
trait D50T
  fun name(): String => "T"
  fun f(x: D50T val = object val is D50T end): String => x.name()

// Do not reorder: D51T must stay before D51C and D51Run.
trait D51T
  fun name(): String => "T"
  fun f(x: D51T val = object val is D51T end): String => x.name()
class D51C is D51T
  fun name(): String => "C"
primitive D51Run
  fun apply(env: Env) => _P(env,
    "default-argument-literal-ignores-class-override-trait-first",
    D51C.f())

// Do not reorder: D52U must stay after D52T.
trait D52T
  fun p(x: D52U val = object val is D52U end): String => x.u()
trait D52U
  fun u(y: String = "u"): String => y
class D52C is D52T
primitive D52Run
  fun apply(env: Env) => _P(env,
    "default-argument-literal-of-other-trait-declared-after",
    D52C.p())

// Do not reorder: D53U must stay before D53T.
trait D53U
  fun u(): String => "u"
trait D53T
  fun p(x: D53U val = object val is D53U end): String => x.u()
class D53C is D53T
primitive D53Run
  fun apply(env: Env) => _P(env,
    "default-argument-literal-of-other-trait-declared-before",
    D53C.p())

trait D54T
  fun name(): String => "T"
class D54C is D54T
  fun p(x: D54T val = object val is D54T end): String => x.name()
primitive D54Run
  fun apply(env: Env) => _P(env,
    "default-argument-literal-of-provided-trait-in-class-method",
    D54C.p())

primitive D55Run
  fun apply(env: Env) =>
    _P(env,
      "default-argument-literal-provides-trait-that-calls-back-class",
      D55C.m())
class val D55C is D55T
trait D55T
  fun name(): String => "t"
  fun m(x: D55S val = object val is D55S fun name(): String => "lit" end): String => x.name()
trait D55S
  fun name(): String
  fun k(): String => D55C.m()

primitive D56Run
  fun apply(env: Env) =>
    _P(env,
      "default-argument-literal-provides-trait-that-calls-back-primitive",
      D56P.m())
primitive D56P
  fun m(x: D56S val = object val is D56S fun name(): String => "lit" end): String => x.name()
trait D56S
  fun name(): String
  fun k(): String => D56P.m()

trait D57U[B: Any val]
  fun h(x: Any val = object val is D57T[B] end): String => "h"

trait D57T[A: Any val]
  fun m(u: D57U[A] val): String => u.h()
  fun n(): String => "T"

primitive D57UP[B: Any val] is D57U[B]

class val D57C is D57T[U8]
  new val create() => None

primitive D57Run
  fun apply(env: Env) =>
    _P(env,
      "default-argument-literal-same-type-argument",
      D57C.m(D57UP[U8]) + D57C.n())

class D58G[A: Any val]
  new create() => None
  fun f(x: Array[A] val = recover val Array[A] end): USize => x.size()
primitive D58Run
  fun apply(env: Env) => _P(env,
    "default-argument-mentions-class-type-parameter",
    D58G[U8].f().string() + D58G[String].f().string())

trait D59S1
  fun f[B: Stringable val](a: B, s: Array[B] = Array[B]): String

trait D59S2 is D59S1
  fun f[A: Stringable val](a: A, s: Array[A] = Array[A]): String =>
    a.string() + s.size().string()

trait D59Merged is (D59S1 & D59S2)

class D59C1 is D59S2
  new create() => None
class D59C2 is D59Merged
  new create() => None
  fun f[C: Stringable val](a: C, s: Array[C] = Array[C]): String =>
    a.string() + s.size().string()

primitive D59Run
  fun apply(env: Env) =>
    _P(env,
      "default-argument-method-type-parameter-renamed-across-traits",
      D59C1.f[U8](17))
    let merged: D59Merged = D59C2
    _P(env,
      "default-argument-method-type-parameter-renamed-across-traits",
      merged.f[U8](17))
    _P(env,
      "default-argument-method-type-parameter-renamed-across-traits",
      D59C1~f[String]("x")())
    let s: D59S1 = D59C1
    _P(env,
      "default-argument-method-type-parameter-renamed-across-traits",
      s.f[U8](3))

primitive D60P
  fun f(x: U8 = D60P.g(1)): U8 => x
  fun g(y: U8 = D60P.f()): U8 => y
primitive D60Run
  fun apply(env: Env) => _P(env,
    "default-argument-mutual-defaults-without-cycle",
    D60P.f().string() + " " + D60P.g().string())

primitive D61P
  fun f(x: U8 = D61P.g(1)): U8 => x
  fun g(y: U8 = D61P.f(), z: U8 = 2): U8 => y + z
primitive D61Run
  fun apply(env: Env) => _P(env,
    "default-argument-mutual-defaults-without-cycle-second-parameter",
    D61P.f(5).string() + " " + D61P.g(4).string())

trait D62T
  fun f[A: Stringable val](a: A, s: Array[A] = Array[A]): String =>
    a.string() + s.size().string()

class D62C is D62T
  new create() => None

primitive D62Run
  fun apply(env: Env) =>
    _P(env,
      "default-argument-names-method-type-parameter",
      D62C.f[U8](17))
    _P(env,
      "default-argument-names-method-type-parameter",
      D62C.f[String]("1x"))
    let g = D62C~f[U8](19)
    _P(env,
      "default-argument-names-method-type-parameter",
      g())
    let t: D62T = D62C
    _P(env,
      "default-argument-names-method-type-parameter",
      t.f[U8](15))

interface val D63Greeter
  fun greet(x: String = "iface default"): String
primitive D63Hi is D63Greeter
  fun greet(x: String = "Hi default"): String => x
trait D63T[A: D63Greeter val, B: Any val]
  fun run(a: A): String =>
    iftype (A, B) <: (D63Hi, U8) then a.greet() else "-" end
class D63G2[Bx: Any val] is D63T[D63Hi, Bx]
  new create() => None
class D63Gen[Ax: D63Greeter val, Bx: Any val] is D63T[Ax, Bx]
  new create() => None
primitive D63Run
  fun apply(env: Env) =>
    _P(env,
      "default-argument-narrowed-call-uses-objects-default",
      D63G2[U8].run(D63Hi))
    _P(env,
      "default-argument-narrowed-call-uses-objects-default",
      D63G2[String].run(D63Hi))
    _P(env,
      "default-argument-narrowed-call-uses-objects-default",
      D63Gen[D63Hi, U8].run(D63Hi))

interface val D64Greeter
  fun greet(x: String = "iface default"): String
primitive D64Hi is D64Greeter
  fun greet(x: String = "Hi default"): String => x
class D64G[A: D64Greeter val]
  new create() => None
  fun narrowed(a: A): String =>
    iftype A <: D64Hi then a.greet() else "-" end
primitive D64Run
  fun apply(env: Env) => _P(env,
    "default-argument-narrowed-type-param-receiver-generic-class",
    D64G[D64Hi].narrowed(D64Hi))

trait D65V[A: Any val]
  fun f(x: D65T[Array[A] val] val = D65W[A]): String => x.n()
class val D65W[A: Any val] is D65T[Array[A] val]
  new val create() => None
trait D65T[A: Any val]
  fun n(): String => "n"
  fun g(v: D65V[A] val): String => v.f()
class val D65C is D65T[U8]
  new val create() => None
class val D65D is D65V[U8]
  new val create() => None
primitive D65Run
  fun apply(env: Env) =>
    _P(env,
      "default-argument-nested-type-arg-default-named-class",
      D65C.g(D65D))

trait D66Named
  fun name(): String
class D66G[A: Any val]
  new create() => None
  fun f(x: D66Named val = object val is D66Named fun name(): String => iftype A <: U8 then "u8" else "other" end end): String => x.name()
primitive D66Run
  fun apply(env: Env) => _P(env,
    "default-argument-object-literal-uses-class-type-parameter",
    D66G[U8].f() + " " + D66G[String].f())

// Do not reorder: D67T1.m must stay before D67T1.h.
trait D67T1
  fun m(t: D67T2): String => t.h()
  fun h(x: Any val = object val end): String => "h"
trait D67T2 is D67T1
class D67C is D67T2
primitive D67Run
  fun apply(env: Env) => _P(env,
    "default-argument-object-literal-via-sub-trait-receiver",
    D67C.m(D67C))

// Do not reorder: D68T1.h must stay before D68T1.m.
trait D68T1
  fun h(x: Any val = object val end): String => "h"
  fun m(t: D68T2): String => t.h()
trait D68T2 is D68T1
class D68C is D68T2
primitive D68Run
  fun apply(env: Env) => _P(env,
    "default-argument-object-literal-via-sub-trait-receiver-h-first",
    D68C.m(D68C))

trait D69T[A: Any val]
  fun d(x: String = "plain-default"): String => "T default " + x
  fun d(x: String = iftype A <: U8 then "u8-default" else "other-default" end)
    : String iftype A <: U8 =>
    "T u8 " + x

trait D69S is D69T[U8]
  fun d(x: String = "s-default"): String => "S default " + x

class D69C is D69S
  new create() => None

primitive D69Run
  fun apply(env: Env) => _P(env,
    "default-argument-on-true-guarded-specialization-overridden-by-subtrait",
    D69C.d())

trait D70V[A: Any val]
  fun f(x: D70T[Array[A] val] val = object val is D70T[Array[A] val] end): String =>
    x.n()
trait D70T[A: Any val]
  fun n(): String => "n"
  fun g(v: D70V[A] val): String => v.f()
class val D70C is D70T[U8]
  new val create() => None
class val D70D is D70V[U8]
  new val create() => None
primitive D70Run
  fun apply(env: Env) =>
    _P(env,
      "default-argument-other-trait-growing-literal-called-in-trait",
      D70C.g(D70D))

trait D71V
  fun f(x: D71T val = object val is D71T end): String => x.n()
trait D71T
  fun n(): String => "n"
  fun g(v: D71V val): String => v.f()
class val D71C is D71T
  new val create() => None
class val D71D is D71V
  new val create() => None
primitive D71Run
  fun apply(env: Env) =>
    _P(env,
      "default-argument-other-trait-literal-called-in-trait",
      D71C.g(D71D))

primitive D72P
  fun positional(x: U8 = D72P~positional(1)()): U8 => x

  fun named(x: U8 = D72P~named(where x = 2)()): U8 => x

  fun later(x: U8 = 3, y: U8 = D72P~later(where y = 4)()): U8 => x + y

  fun after_required(x: U8, y: U8 = D72P~after_required(1, 2)()): U8 => x + y

  fun generic[A: Any val](x: U8 = D72P~generic[A](5)()): U8 => x

  fun in_iftype[A: Any val](
    x: U8 = iftype A <: U8 then D72P~in_iftype[A](6)() else 0 end)
    : U8
  =>
    x

class D72C
  let x: U8

  new create(x': U8 = D72C~create(7)().x) =>
    x = x'

primitive D72Run
  fun apply(env: Env) =>
    _P(env,
      "default-argument-partially-applies-own-method",
      "positional " + D72P.positional().string())
    _P(env,
      "default-argument-partially-applies-own-method",
      "named " + D72P.named().string())
    _P(env,
      "default-argument-partially-applies-own-method",
      "later " + D72P.later().string())
    _P(env,
      "default-argument-partially-applies-own-method",
      "after_required " + D72P.after_required(4).string())
    _P(env,
      "default-argument-partially-applies-own-method",
      "generic " + D72P.generic[U8]().string())
    _P(env,
      "default-argument-partially-applies-own-method",
      "in_iftype " + D72P.in_iftype[U8]().string())
    _P(env,
      "default-argument-partially-applies-own-method",
      "constructor " + D72C.x.string())

trait D73T
  fun name(): String => "T"
  fun f(x: D73T val = object val is D73T fun name(): String => "d" end): String => x.name()
  fun k(): D73T val => object val is D73T end
class val D73C is D73T
  new val create() => None
primitive D73Run
  fun apply(env: Env) => _P(env,
    "default-argument-reached-only-through-trait-literal",
    D73C.k().f())

trait D75T
  fun name(): String => "T"
  fun p(x: D75T val = object val is D75T end): String => x.name()

class D75C is D75T

primitive D75Run
  fun apply(env: Env) =>
    _P(env,
      "default-argument-self-providing-literal-called-directly",
      D75C.p())

trait D76T
  fun name(): String => "T"
  fun p(x: D76T val = object val is D76T end): String => x.name()
  fun m(): String => D76C.p()

class D76C is D76T

primitive D76Run
  fun apply(env: Env) =>
    _P(env,
      "default-argument-self-providing-literal-called-in-trait",
      D76C.m())

// Do not reorder: D77Run and D77C must stay before D77T.
primitive D77Run
  fun apply(env: Env) => _P(env,
    "default-argument-self-providing-literal-class-first",
    D77C.m() + D77C.m(D77C))
class val D77C is D77T
trait D77T
  fun name(): String => "t"
  fun m(x: D77T val = object val is D77T fun name(): String => "lit" end): String => x.name()

primitive D78Run
  fun apply(env: Env) =>
    let t: D78T val = D78C
    _P(env,
      "default-argument-self-providing-literal-through-trait-type",
      t.m())
class val D78C is D78T
trait D78T
  fun name(): String => "t"
  fun m(x: D78T val = object val is D78T fun name(): String => "lit" end): String => x.name()

// Do not reorder: D79T must stay before D79C and D79Run.
trait D79T
  fun name(): String => "t"
  fun m(x: D79T val = object val is D79T fun name(): String => "lit" end): String => x.name()
class val D79C is D79T
primitive D79Run
  fun apply(env: Env) => _P(env,
    "default-argument-self-providing-literal-trait-first",
    D79C.m() + D79C.m(D79C))

trait D80T
  fun name(): String => "T"
class D80C
  fun p(x: D80T val = object val is D80T end): String => x.name()
primitive D80Run
  fun apply(env: Env) => _P(env,
    "default-argument-trait-literal-in-class-not-providing-it",
    D80C.p())

trait D81T
  fun label(): String => "t"
  fun mk(): String =>
    let o = object is D81T fun g(x: U8 = 3): U8 => x end
    o.g().string()
class D81C is D81T
primitive D81Run
  fun apply(env: Env) => _P(env,
    "default-argument-trait-literal-own-default-called-in-trait",
    D81C.mk())

primitive D82Three
  fun apply(): U8 => 3
trait D82T
  fun label(): String => "t"
  fun mk(): String =>
    let o = object is D82T fun g(x: U8 = D82Three()): U8 => x end
    o.g().string() + o.label()
class D82C is D82T
primitive D82Run
  fun apply(env: Env) => _P(env,
    "default-argument-trait-literal-own-default-names-primitive",
    D82C.mk())

primitive D83Three
  fun apply(): U8 => 3
trait D83T
  fun label(): String => "t"
  fun mk(): String =>
    let o = object is D83S fun g(x: U8 = D83Three()): U8 => x end
    o.g().string() + o.label()
trait D83S is D83T
  fun label(): String => "s"
class D83C is D83T
primitive D83Run
  fun apply(env: Env) => _P(env,
    "default-argument-trait-literal-own-default-provides-subtrait",
    D83C.mk())

primitive D84Three
  fun apply(): U8 => 3
trait D84T
  fun label(): String => "t"
  fun mk(): String =>
    let o = object is D84T fun g(x: U8 = D84Three()): U8 => x end
    o.g().string() + o.label()
primitive D84Run
  fun apply(env: Env) =>
    let o: D84T val = object val is D84T end
    _P(env,
      "default-argument-trait-literal-own-default-via-object-literal",
      o.mk())

interface val D85Greeter
  fun greet(x: String = "iface default"): String

primitive D85Hi is D85Greeter
  fun greet(x: String = "Hi default"): String => x

trait D85T[A: D85Greeter val]
  fun run(a: A): String => a.greet()

class D85C is D85T[D85Hi]
class D85G[B: D85Greeter val] is D85T[B]

primitive D85Run
  fun apply(env: Env) =>
    _P(env,
      "default-argument-type-param-receiver-named-and-generic-class",
      "C:    " + D85C.run(D85Hi))
    _P(env,
      "default-argument-type-param-receiver-named-and-generic-class",
      "G[Hi]: " + D85G[D85Hi].run(D85Hi))

interface val D86Greeter
  fun greet(x: String = "iface default"): String

primitive D86Hi is D86Greeter
  fun greet(x: String = "Hi default"): String => x

trait D86T[A: D86Greeter val]
  fun plain(a: A): String => a.greet()
  fun narrowed(a: A): String =>
    iftype A <: D86Hi then a.greet() else "-" end

class D86C is D86T[D86Hi]
class D86G[B: D86Greeter val] is D86T[B]

primitive D86Run
  fun apply(env: Env) =>
    _P(env,
      "default-argument-type-param-receiver-with-iftype",
      "C plain:     " + D86C.plain(D86Hi))
    _P(env,
      "default-argument-type-param-receiver-with-iftype",
      "C narrowed:  " + D86C.narrowed(D86Hi))
    _P(env,
      "default-argument-type-param-receiver-with-iftype",
      "G plain:     " + D86G[D86Hi].plain(D86Hi))
    _P(env,
      "default-argument-type-param-receiver-with-iftype",
      "G narrowed:  " + D86G[D86Hi].narrowed(D86Hi))

class D87A
  fun f(x: U64 = 1): U64 => x
class D87B
  fun f(x: U64 = 2): U64 => x + 10
primitive D87Run
  fun apply(env: Env) =>
    let u: (D87A | D87B) = D87B
    let v: (D87B | D87A) = D87A
    _P(env,
      "default-argument-union-receiver-class-first-default",
      u.f().string() + " " + v.f().string())

interface val D88Greeter
  fun greet(x: String = "iface default"): String
primitive D88Hi is D88Greeter
  fun greet(x: String = "Hi default"): String => x
primitive D88Run
  fun apply(env: Env) =>
    let g: (D88Greeter val | D88Hi) = D88Hi
    _P(env,
      "default-argument-union-receiver-interface-first-default",
      g.greet())

interface D89Mk
  new create()
  fun s(): String
class D89K
  new create() => None
  fun s(): String => "k"
trait D89T
  fun m[B: D89Mk](x: B = B.create()): String => x.s()
class D89C is D89T
  new create() => None
primitive D89Run
  fun apply(env: Env) => _P(env,
    "default-argument-uses-method-type-param-constructor",
    D89C.m[D89K]())
