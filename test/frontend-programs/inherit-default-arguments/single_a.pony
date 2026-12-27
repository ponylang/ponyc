trait D04T[A: Any val]
  fun n(): String => "t"
  fun k(v: D04V[A] val): String => v.g()
  fun f(x: D04T[Array[A] val] val = object val is D04T[Array[A] val] end): String =>
    x.n()

trait D04V[A: Any val]
  fun n(): String => "v"
  fun j(t: D04T[A] val): String => t.f()
  fun g(x: D04V[Array[A] val] val = object val is D04V[Array[A] val] end): String =>
    x.n()

class val D04C is D04T[U8]
  new val create() => None
class val D04D is D04V[U8]
  new val create() => None

primitive D04Run
  fun apply(env: Env) =>
    _P(env,
      "default-argument-call-through-trait-type-uses-inherited-default",
      D04C.k(D04D) + D04D.j(D04C))

trait D05T1
  fun partial[A: Any val](x: U8 = D05P.c()~partial[U8](1)()): U8

  fun partial_named[A: Any val](
    x: U8 = D05P.c()~partial_named[U8](where x = 2)())
    : U8

  fun named[A: Any val](x: U8 = D05P.c().named[U8](where x = 3)): U8

  fun inferred[A: Any val](a: A, x: U8 = D05P.c()~inferred(U8(0), 4)()): U8

  fun through_other[A: Any val](x: U8 = D05P.other(D05P.c())): U8

  fun chain[A: Any val](x: U8 = (D05P.c().>chain[U8](5); 6)): U8

trait D05T2
  fun partial[A: Any val](x: U8 = 10): U8
  fun partial_named[A: Any val](x: U8 = 10): U8
  fun named[A: Any val](x: U8 = 10): U8
  fun inferred[A: Any val](a: A, x: U8 = 10): U8
  fun through_other[A: Any val](x: U8 = 10): U8
  fun chain[A: Any val](x: U8 = 10): U8

class D05C is (D05T1 & D05T2)
  new create() => None

  fun partial[A: Any val](x: U8 = D05P.c()~partial[U8](1)()): U8 => x

  fun partial_named[A: Any val](
    x: U8 = D05P.c()~partial_named[U8](where x = 2)())
    : U8
  =>
    x

  fun named[A: Any val](x: U8 = D05P.c().named[U8](where x = 3)): U8 => x

  fun inferred[A: Any val](a: A, x: U8 = D05P.c()~inferred(U8(0), 4)()): U8 => x

  fun through_other[A: Any val](x: U8 = D05P.other(D05P.c())): U8 => x

  fun chain[A: Any val](x: U8 = (D05P.c().>chain[U8](5); 6)): U8 => x

primitive D05P
  fun c(): (D05T1 & D05T2) => D05C

  fun other(t: (D05T1 & D05T2), y: U8 = D05P.c()~through_other[U8](7)()): U8 => y

primitive D05Run
  fun apply(env: Env) =>
    let c = D05P.c()
    _P(env,
      "default-argument-calls-own-generic-method-on-intersection",
      "partial " + c.partial[U8]().string())
    _P(env,
      "default-argument-calls-own-generic-method-on-intersection",
      "partial_named " + c.partial_named[U8]().string())
    _P(env,
      "default-argument-calls-own-generic-method-on-intersection",
      "named " + c.named[U8]().string())
    _P(env,
      "default-argument-calls-own-generic-method-on-intersection",
      "inferred " + c.inferred(U8(0)).string())
    _P(env,
      "default-argument-calls-own-generic-method-on-intersection",
      "through_other " + c.through_other[U8]().string())
    _P(env,
      "default-argument-calls-own-generic-method-on-intersection",
      "chain " + c.chain[U8]().string())

interface val D06Make
  new val create()
primitive D06MadeA
primitive D06MadeB
type D06Made is (D06MadeA | D06MadeB)
trait val D06M
  fun f[A: D06Made](x: U8 = 5): U8
trait val D06N
  fun f[A: D06Make val](x: U8 = D06P.r()~f[D06Made](1)()): U8
trait val D06B
  fun f[A: D06Made](x: U8): U8
type D06R is (D06M | (D06N & D06B))
class val D06MM is D06M
  new val create() => None
  fun f[A: D06Made](x: U8 = 5): U8 => x
primitive D06P
  fun r(): D06R => D06MM
class val D06NN is D06N
  new val create() => None
  fun f[A: D06Make val](x: U8 = D06P.r()~f[D06Made](1)()): U8 => x + 1
primitive D06Run
  fun apply(env: Env) =>
    let n: D06N = D06NN
    _P(env,
      "default-argument-calls-own-method-needing-concrete-type-argument",
      n.f[D06MadeA]().string())

interface val D07Make
  new val create()

primitive D07P
  new create() => None
  new special() => None
  fun text(): String => "255"

primitive D07Q

trait D07Foo[A: D07Make]
  fun f(s: String = iftype A <: D07P then A.special().text() else "other" end): String => s
class D07Bar is D07Foo[D07Q]
  new create() => None
primitive D07Run
  fun apply(env: Env) =>
    let t: D07Foo[D07Q] = D07Bar
    _P(env,
      "default-argument-dead-branch-through-trait-typed-receiver",
      t.f())

// Do not reorder: D08Run must stay before D08P, D08Mk, D08T, and D08C.
primitive D08Run
  fun apply(env: Env) => _P(env,
    "default-argument-default-reaches-trait-calling-back-main-first",
    D08P.f().string() + " " + D08C.n().string())
primitive D08P
  fun f(y: U8 = D08Mk().m()): U8 => y
primitive D08Mk
  fun apply(): D08T val => D08C
trait D08T
  fun m(x: U8 = 1): U8 => x
  fun n(): U8 => D08P.f()
class val D08C is D08T
  new val create() => None

// Do not reorder: D09Run must stay after D09P, D09Mk, D09T, and D09C.
primitive D09P
  fun f(y: U8 = D09Mk().m()): U8 => y
primitive D09Mk
  fun apply(): D09T val => D09C
trait D09T
  fun m(x: U8 = 1): U8 => x
  fun n(): U8 => D09P.f()
class val D09C is D09T
  new val create() => None
primitive D09Run
  fun apply(env: Env) => _P(env,
    "default-argument-default-reaches-trait-calling-back-main-last",
    D09P.f().string() + " " + D09C.n().string())

trait D10T
  fun name(): String => "T"
  fun p(x: String = (object val is D10T end).name()): String => x

class D10C is D10T

primitive D10Run
  fun apply(env: Env) =>
    _P(env,
      "default-argument-expression-calls-self-providing-literal",
      D10C.p())

trait D11T[A: Any val]
  fun n(): String => "n"
  fun f(x: D11T[Array[A] val] val = object val is D11T[Array[A] val] end): String =>
    x.n()
  fun k(): String => f()

class val D11C is D11T[U8]
  new val create() => None

primitive D11Run
  fun apply(env: Env) =>
    _P(env,
      "default-argument-growing-literal-called-from-trait-and-directly",
      D11C.k() + D11C.f())

// Do not reorder: D12Run and D12C must stay before D12T.
primitive D12Run
  fun apply(env: Env) =>
    _P(env,
      "default-argument-growing-literal-called-from-trait-class-first",
      D12C.k())

class val D12C is D12T[U8]
  new val create() => None

trait D12T[A: Any val]
  fun n(): String => "n"
  fun k(): String => f()
  fun f(x: D12T[Array[A] val] val = object val is D12T[Array[A] val] end): String =>
    x.n()

// Do not reorder: D13T must stay before D13C and D13Run.
trait D13T[A: Any val]
  fun n(): String => "n"
  fun k(): String => f()
  fun f(x: D13T[Array[A] val] val = object val is D13T[Array[A] val] end): String =>
    x.n()

class val D13C is D13T[U8]
  new val create() => None

primitive D13Run
  fun apply(env: Env) =>
    _P(env,
      "default-argument-growing-literal-called-from-trait-trait-first",
      D13C.k())

trait D14T[A: Any val]
  fun n(): String => "n"
  fun f(x: D14T[Array[A] val] val = object val is D14T[Array[A] val] end): String => x.n()
class D14C is D14T[U8]
  fun n(): String => "C"
primitive D14Run
  fun apply(env: Env) =>
    let t: D14T[U8] = D14C
    _P(env,
      "default-argument-growing-trait-literal-default-called",
      t.f())

primitive D15P

trait D15T
  fun f(x: Bool = (D15P is D15P), y: Bool = try error else true end): Bool =>
    x and y

class D15C is D15T
  new create() => None

primitive D15Run
  fun apply(env: Env) => _P(env,
    "default-argument-identity-and-try-defaults-in-provided-method",
    D15C.f().string())

interface val D16Make
  new val create()

primitive D16P
  new create() => None
  new special() => None
  fun text(): String => "255"

primitive D16Q

class D16Bar[A: D16Make]
  new create() => None
  fun f(s: String = iftype A <: D16P then A.special().text() else "other" end): String => s
primitive D16Run
  fun apply(env: Env) => _P(env,
    "default-argument-iftype-in-default-per-type-arg",
    D16Bar[D16Q].f()); _P(env,
    "default-argument-iftype-in-default-per-type-arg",
    D16Bar[D16P].f())

trait val D17Bar
trait val D17Qux

primitive D17B is D17Bar
primitive D17BQ is (D17Bar & D17Qux)

primitive D17Own
  fun f[X: Any val](x: X, y: U8 = iftype X <: D17Bar then 10 else 30 end): U8 =>
    y

trait D17T
  fun f[X: Any val](x: X, y: U8 = iftype X <: D17Bar then 10 else 30 end): U8 =>
    y

interface D17I
  fun f[X: Any val](x: X, y: U8 = iftype X <: D17Bar then 10 else 30 end): U8 =>
    y

trait D17T2 is D17T

trait D17Tuple
  fun f[X: Any val, Y: Any val](x: X, w: Y,
    y: U8 = iftype (X, Y) <: (D17Bar, D17Bar) then 10 else 30 end): U8
  =>
    y

trait D17Nested
  fun f[X: Any val](x: X,
    y: U8 =
      iftype X <: D17Bar then
        iftype X <: D17Qux then 11 else 10 end
      elseif X <: U8 then
        20
      else
        30
      end)
    : U8
  =>
    y

trait D17Mixed[A: Any val]
  fun f[X: Any val](x: X, z: U8 = 0,
    y: U8 = iftype (A, X) <: (D17Bar, D17Bar) then 1 else 3 end): U8
  =>
    y

primitive D17FromT is D17T
primitive D17FromI is D17I
primitive D17FromT2 is D17T2
class D17G[Q: Any val] is D17T
  new create() => None
primitive D17FromTuple is D17Tuple
primitive D17FromNested is D17Nested
class D17FromMixed[Q: Any val] is D17Mixed[Q]
  new create() => None

primitive D17Run
  fun apply(env: Env) =>
    let t: D17T val = D17FromT2
    _P(env,
      "default-argument-iftype-on-method-type-parameter-per-type-arg",
      D17Own.f[D17B](D17B).string() + " " + D17Own.f[U8](1).string())
    _P(env,
      "default-argument-iftype-on-method-type-parameter-per-type-arg",
      D17FromT.f[D17B](D17B).string() + " " + D17FromT.f[U8](1).string())
    _P(env,
      "default-argument-iftype-on-method-type-parameter-per-type-arg",
      D17FromI.f[D17B](D17B).string() + " " + D17FromI.f[U8](1).string())
    _P(env,
      "default-argument-iftype-on-method-type-parameter-per-type-arg",
      D17FromT2.f[D17B](D17B).string() + " " + D17FromT2.f[U8](1).string())
    _P(env,
      "default-argument-iftype-on-method-type-parameter-per-type-arg",
      t.f[D17B](D17B).string() + " " + t.f[U8](1).string())
    _P(env,
      "default-argument-iftype-on-method-type-parameter-per-type-arg",
      D17G[U8].f[D17B](D17B).string() + " " + D17G[U8].f[U8](1).string())
    let pb = D17FromT~f[D17B](D17B)
    let pu = D17FromT~f[U8](1)
    _P(env,
      "default-argument-iftype-on-method-type-parameter-per-type-arg",
      pb().string() + " " + pu().string())
    _P(env,
      "default-argument-iftype-on-method-type-parameter-per-type-arg",
      D17FromTuple.f[D17B, D17B](D17B, D17B).string() + " " +
      D17FromTuple.f[D17B, U8](D17B, 1).string())
    _P(env,
      "default-argument-iftype-on-method-type-parameter-per-type-arg",
      D17FromNested.f[D17BQ](D17BQ).string() + " " +
      D17FromNested.f[D17B](D17B).string() + " " + D17FromNested.f[U8](1).string() + " " +
      D17FromNested.f[String]("s").string())
    _P(env,
      "default-argument-iftype-on-method-type-parameter-per-type-arg",
      D17FromMixed[D17B].f[D17B](D17B).string() + " " +
      D17FromMixed[D17B].f[U8](1).string())
    _P(env,
      "default-argument-iftype-on-method-type-parameter-per-type-arg",
      D17FromMixed[U8].f[D17B](D17B).string() + " " +
      D17FromMixed[U8].f[U8](1).string())

interface val D18Greeter
  fun greet(x: String = "iface default"): String
primitive D18Hi is D18Greeter
  fun greet(x: String = "Hi default"): String => x
trait D18T[A: Any val]
  fun mk(): D18Greeter val
  fun run(): String =>
    let g = iftype A <: U8 then mk() else D18Hi end
    g.greet()
class D18C is D18T[D18Hi]
  new create() => None
  fun mk(): D18Hi => D18Hi
primitive D18Run
  fun apply(env: Env) => _P(env,
    "default-argument-iftype-result-uses-objects-default",
    D18C.run())

primitive D19Three
  fun apply(): U8 => 3
trait D19T
  fun label(): String => "t"
  fun mk(): String =>
    let o = object is D19S fun g(x: U8 = D19Three()): U8 => x end
    o.g().string() + o.label()
trait D19S
  fun label(): String => "s"
  fun other(): String => D19C.mk()
class D19C is D19T
primitive D19Run
  fun apply(env: Env) => _P(env,
    "default-argument-in-trait-literal-whose-trait-calls-host",
    D19C.mk())

trait D20T
  fun foo(x: String = "trait"): String
  fun bar(): String => foo()
class D20C is D20T
  new create() => None
  fun foo(x: String = "class"): String => x
primitive D20Run
  fun apply(env: Env) => _P(env,
    "default-argument-inherited-call-uses-class-default-of-abstract-method",
    D20C.bar())

trait D21T
  fun f(x: U64 = 1): U64 => x
  fun g(): U64 => f()
class val D21C is D21T
  new val create() => None
  fun f(x: U64 = 2): U64 => x
primitive D21Run
  fun apply(env: Env) =>
    _P(env,
      "default-argument-inherited-call-uses-class-default-of-overridden-method",
      D21C.g().string())

trait D22T
  fun f(x: U64 = 1): U64 => x
  fun g(): U64 => f()
trait D22M
  fun mk(): D22T val => object val is D22T fun f(x: U64 = 2): U64 => x end
class val D22C is D22M
  new val create() => None
primitive D22Run
  fun apply(env: Env) =>
    _P(env,
      "default-argument-inherited-call-uses-literals-own-default",
      D22C.mk().g().string())

interface D23Greeter
  fun greet(x: String = "iface default"): String
class D23Hi is D23Greeter
  new create() => None
  fun greet(x: String = "Hi default"): String => x
trait D23T
  fun g(): D23Greeter
  fun run(): String => g().greet()
class D23C is D23T
  new create() => None
  fun g(): D23Hi => D23Hi
primitive D23Run
  fun apply(env: Env) =>
    _P(env,
      "default-argument-inherited-call-uses-result-objects-default",
      D23C.run())
    let t: D23T = D23C
    _P(env,
      "default-argument-inherited-call-uses-result-objects-default",
      t.g().greet())

trait D25T
  fun f(x: U8 = 3): String => x.string()
  fun k(): D25T val => object val is D25T end
class val D25C is D25T
  new val create() => None
primitive D25Run
  fun apply(env: Env) => _P(env,
    "default-argument-inherited-through-trait-literal-class",
    D25C.k().f() + D25C.k().k().f())

trait D26T
  fun label(): String => "t"
  fun mk(): String =>
    let o = object is (D26T & D26S)
      fun label(): String => "o"
      fun g(x: U8 = 3): U8 => x
    end
    o.g().string() + o.label()
trait D26S
  fun label(): String => "s"
class D26C is D26T
primitive D26Run
  fun apply(env: Env) => _P(env,
    "default-argument-intersection-literal-own-constant-default",
    D26C.mk())

primitive D27Three
  fun apply(): U8 => 3
// Do not reorder: D27C and D27Run must stay before D27S and D27T.
class D27C is D27T
primitive D27Run
  fun apply(env: Env) => _P(env,
    "default-argument-intersection-literal-own-default-class-first",
    D27C.mk())
trait D27S
  fun label(): String => "s"
trait D27T
  fun label(): String => "t"
  fun mk(): String =>
    let o = object is (D27T & D27S)
      fun label(): String => "o"
      fun g(x: U8 = D27Three()): U8 => x
    end
    o.g().string() + o.label()

primitive D28Three
  fun apply(): U8 => 3
// Do not reorder: D28T and D28S must stay before D28C and D28Run.
trait D28T
  fun label(): String => "t"
  fun mk(): String =>
    let o = object is (D28T & D28S)
      fun label(): String => "o"
      fun g(x: U8 = D28Three()): U8 => x
    end
    o.g().string() + o.label()
trait D28S
  fun label(): String => "s"
class D28C is D28T
primitive D28Run
  fun apply(env: Env) => _P(env,
    "default-argument-intersection-literal-own-default-trait-first",
    D28C.mk())

interface val D29Greeter
  fun greet(x: String = "Greeter default"): String
interface val D29Waver
  fun greet(x: String = "Waver default"): String
primitive D29Hi is (D29Greeter & D29Waver)
  fun greet(x: String = "Hi default"): String => x
primitive D29G
  fun r1(x: (D29Waver & D29Greeter)): String => x.greet()
  fun r2(x: (D29Greeter & D29Waver)): String => x.greet()
  fun r3[A: (D29Waver & D29Greeter)](x: A): String => x.greet()
  fun r4[A: (D29Greeter & D29Waver)](x: A): String => x.greet()
primitive D29Run
  fun apply(env: Env) =>
    _P(env,
      "default-argument-intersection-receiver-default-order",
      D29G.r1(D29Hi) + " / " + D29G.r2(D29Hi))
    _P(env,
      "default-argument-intersection-receiver-default-order",
      D29G.r3[D29Hi](D29Hi) + " / " + D29G.r4[D29Hi](D29Hi))

trait D30T
  fun n(): String => "n"
  fun f(x: D30T val = object val is D30T end): String => x.n()
class D30C is D30T
primitive D30Run
  fun apply(env: Env) =>
    let t: D30T = D30C
    _P(env,
      "default-argument-is-literal-of-own-trait",
      t.f())
