use l = "lib"

primitive _P01Priv
  fun v(): U8 => 99
  fun _w(): U8 => 98

trait P01S1 is l.P01T0

trait P01S2 is P01S1
  fun k(): U8 => g()

class P01C is P01S2
  fun g(x: U8 = 9): U8 => x

class P01D is P01S2
  fun g(x: U8 = 8): U8 => x

class P01E is l.P01T1

primitive P01G
  fun sum[A: l.P01T1 #read](a: A): U8 => a.p() + a.q()

primitive P01Run
  fun apply(env: Env) =>
    let t0: l.P01T0 = P01C
    let s1: P01S1 = P01C
    let s2: P01S2 = P01D
    let partial = s2~g()
    _P(env,
      "privacy-abstract-method-default-through-subtrait-chain",
      t0.g().string())
    _P(env,
      "privacy-abstract-method-default-through-subtrait-chain",
      s1.g().string())
    _P(env,
      "privacy-abstract-method-default-through-subtrait-chain",
      s2.g().string())
    _P(env,
      "privacy-abstract-method-default-through-subtrait-chain",
      P01C.k().string())
    _P(env,
      "privacy-abstract-method-default-through-subtrait-chain",
      partial().string())
    _P(env,
      "privacy-abstract-method-default-through-subtrait-chain",
      P01C.g().string())
    let t1: l.P01T1 = P01E
    _P(env,
      "privacy-abstract-method-default-through-subtrait-chain",
      t1.p().string())
    _P(env,
      "privacy-abstract-method-default-through-subtrait-chain",
      t1.q().string())
    _P(env,
      "privacy-abstract-method-default-through-subtrait-chain",
      P01G.sum[P01E](P01E).string())

primitive P03Run
  fun apply(env: Env) => _P(env,
    "privacy-default-argument-private-type-used-from-earlier-file",
    l.P03First.go().string() + l.P03Pub.f().string())

primitive P04Run
  fun apply(env: Env) => _P(env,
    "privacy-default-argument-uses-private-type-of-its-package",
    l.P04Pub.f().string())

class P05C is l.P05T
  new create() => None
primitive P05Run
  fun apply(env: Env) => _P(env,
    "privacy-default-argument-uses-private-type-of-trait-package",
    P05C.p())

class P07C is l.P07T[l.P07Box]
  new create() => None
primitive P07Run
  fun apply(env: Env) => _P(env,
    "privacy-default-type-argument-is-private-type-of-trait-package",
    P07C.bar(l.P07MakeBox()))

class P08Bar is l.P08Foo[l.P08PubH]
  new create() => None
primitive P08Run
  fun apply(env: Env) => _P(env,
    "privacy-iftype-inherited-body-private-type-argument-from-main-allowed",
    P08Bar.f(l.P08MakeH()))

class P09Bar is l.P09FooH
  new create() => None
primitive P09Run
  fun apply(env: Env) => _P(env,
    "privacy-iftype-inherited-body-private-type-argument-written-in-lib",
    P09Bar.f(l.P09MakeH()))

class P10Bar is l.P10Foo
  new create() => None
primitive P10Run
  fun apply(env: Env) =>
    _P(env,
      "privacy-inherited-bodies-call-methods-on-private-type",
      P10Bar.describe())
    _P(env,
      "privacy-inherited-bodies-call-methods-on-private-type",
      P10Bar.d2())

class P11C is l.P11T
  new create() => None
primitive P11Run
  fun apply(env: Env) => _P(env,
    "privacy-inherited-body-calls-method-on-private-return-value",
    P11C.bar())

class P13Bar is l.P13Foo
  new create() => None
primitive P13Run
  fun apply(env: Env) =>
    _P(env,
      "privacy-inherited-body-calls-private-type-of-trait-package",
      P13Bar.describe())

class P15Bar is l.P15Foo[l.P15PubH]
  new create() => None
primitive P15Run
  fun apply(env: Env) =>
    _P(env,
      "privacy-inherited-body-names-private-type-in-generic-trait",
      P15Bar.f(l.P15MakeH()))

class P16Bar is l.P16Foo
primitive P16Run
  fun apply(env: Env) =>
    _P(env,
      "privacy-inherited-body-partially-applies-private-constructor",
      P16Bar.make())

primitive _P17Impl is l.P17T
  fun g(): String => "i"
primitive P17Run
  fun apply(env: Env) => _P(env,
    "privacy-inherited-body-types-this-as-other-package-private-type",
    _P17Impl.f())

primitive P18M is l.P18HasSecret
  fun _secret(): String => "main secret"
class P18Bar is l.P18Foo[P18M]
  new create() => None
primitive P18Run
  fun apply(env: Env) =>
    _P(env,
      "privacy-inherited-call-to-private-method-through-type-argument",
      P18Bar.f(P18M))

primitive _P20MainPriv
  fun y(): String => "main._MainPriv"
class P20C is l.P20T
  new create() => None
  fun foo(): _P20MainPriv => _P20MainPriv
primitive P20Run
  fun apply(env: Env) => _P(env,
    "privacy-inherited-default-uses-private-type-from-override",
    P20C.bar())

class P21C is l.P21T
  new create() => None
primitive P21Run
  fun apply(env: Env) => _P(env,
    "privacy-inherited-method-returns-private-type",
    P21C.bar())

primitive P22Run
  fun apply(env: Env) =>
    _P(env,
      "privacy-lambda-in-inherited-body-uses-private-type",
      P22Bar.make())

class P22Bar is l.P22Foo

class P23Bar is l.P23Foo[l.P23PubH]
  new create() => None
primitive P23Run
  fun apply(env: Env) =>
    _P(env,
      "privacy-lambda-private-type-argument-from-main-allowed",
      P23Bar.f(l.P23MakeH()))

class P24Bar is l.P24FooH
  new create() => None
primitive P24Run
  fun apply(env: Env) =>
    _P(env,
      "privacy-lambda-private-type-argument-written-in-lib",
      P24Bar.f(l.P24MakeH()))

class P25Counter is l.P25CounterIncrementer
  var _counter: U64 = 1
  fun _current_counter_value(): U64 => _counter
  fun ref _set_counter_value(v: U64) => _counter = v
  fun ref bump(): U64 => increment_counter(); _counter

primitive P25Run
  fun apply(env: Env) => _P(env,
    "privacy-lib-default-calls-private-methods-implemented-in-main",
    P25Counter.bump().string())

class val _P26C is l.P26Named
  new val create() => None
  fun name(): String => "_C"
primitive P26Run
  fun apply(env: Env) => _P(env,
    "privacy-lib-trait-literal-calls-main-private-class",
    _P26C.m().show())

primitive _P27M
  fun name(): String => "main._M"
class val P27Bar is l.P27Foo[_P27M]
  new val create() => None
primitive P27Run
  fun apply(env: Env) => _P(env,
    "privacy-main-private-type-argument-used-in-lib-trait-literal",
    P27Bar.g(_P27M).show())

class P28Bar is l.P28Foo[l.P28PubH]
  new create() => None
primitive P28Run
  fun apply(env: Env) => _P(env,
    "privacy-nested-lambda-private-type-argument-from-main-allowed",
    P28Bar.f(l.P28MakeH()))

class P29Bar is l.P29FooH
  new create() => None
primitive P29Run
  fun apply(env: Env) => _P(env,
    "privacy-nested-lambda-private-type-argument-written-in-lib",
    P29Bar.f(l.P29MakeH()))

class P31C is l.P31T
  new create() => None
  fun foo(): l.P31PubH => l.P31MakeH()
primitive P31Run
  fun apply(env: Env) => _P(env,
    "privacy-override-narrows-return-to-private-type-allowed",
    P31C.bar())

class P32C is l.P32T
  new create() => None
  fun foo(): l.P32PubL => l.P32MakeL()
primitive P32Run
  fun apply(env: Env) => _P(env,
    "privacy-override-return-type-exposes-private-type-allowed",
    P32C.bar())

primitive P33Run
  fun apply(env: Env) => _P(env,
    "privacy-private-alias-type-argument-beside-growing-trait-literal",
    l.P33Box[l.P33PubH](l.P33MakeH()).show())

class val P34Bar is l.P34Foo[l.P34PubH]
  new val create() => None
primitive P34Run
  fun apply(env: Env) => _P(env,
    "privacy-private-alias-type-argument-grows-through-wrapper",
    P34Bar.g(l.P34MakeH()).show())

class P35C is l.P35T[l.P35PubH]
  new create() => None
primitive P35Run
  fun apply(env: Env) => _P(env,
    "privacy-private-alias-type-argument-reaches-growing-literal",
    P35C.m().m().n())

class val _P36C is l.P36Named
  new val create() => None
  fun name(): String => "_C"
primitive P36Run
  fun apply(env: Env) => _P(env,
    "privacy-private-class-captured-by-inherited-object-literal",
    _P36C.m().string())

primitive P37Run
  fun apply(env: Env) =>
    let o = object is l.P37Foo end
    _P(env,
      "privacy-private-method-in-defaults-inherited-by-object-literal",
      o.d())

primitive P42Run
  fun apply(env: Env) =>
    let x: l.P42PubH = l.P42MakeH()
    _P(env,
      "privacy-private-type-alias-call-in-ordinary-code-allowed",
      x.name())

class val P46Bar is l.P46Foo[l.P46PubH]
  new val create() => None
primitive P46Run
  fun apply(env: Env) => _P(env,
    "privacy-private-type-argument-from-main-val-class-allowed",
    P46Bar.show(l.P46MakeH()))

class val P47Bar is l.P47Foo[l.P47PubH]
  new val create() => None
primitive P47Run
  fun apply(env: Env) => _P(env,
    "privacy-private-type-argument-in-literal-providing-other-trait",
    P47Bar.g().look(l.P47MakeH()))

class P48Bar is l.P48Foo[l.P48PubW]
  new create() => None
primitive P48Run
  fun apply(env: Env) => _P(env,
    "privacy-private-type-argument-inside-alias-judged-in-alias-package",
    P48Bar.f(l.P48MakeW()))

class val P49Bar is l.P49Foo[l.P49PubH]
  new val create() => None
primitive P49Run
  fun apply(env: Env) => _P(env,
    "privacy-private-type-argument-reaches-capture-free-trait-literal",
    P49Bar.g().look(l.P49MakeH()))

class val P50Bar is l.P50Foo[l.P50PubH]
  new val create() => None
primitive P50Run
  fun apply(env: Env) => _P(env,
    "privacy-private-type-argument-reaches-capture-in-trait-literal",
    P50Bar.g(l.P50MakeH()).show())

class val P51Bar is l.P51Foo[l.P51PubH]
  new val create() => None
primitive P51Run
  fun apply(env: Env) => _P(env,
    "privacy-private-type-argument-reaches-lambda-in-trait-literal",
    P51Bar.g(l.P51MakeH()).show())

primitive P52Run
  fun apply(env: Env) =>
    let o = object val is l.P52Foo[l.P52PubH] end
    _P(env,
      "privacy-private-type-argument-reaches-trait-literal-object-literal",
      o.g(l.P52MakeH()).show())

primitive _P53P
  fun string(): String iso^ => "main._P".clone()
class P53Bar is l.P53T[_P53P]
  new create() => None
  fun x(): _P53P => _P53P
primitive P53Run
  fun apply(env: Env) =>
    _P(env,
      "privacy-private-type-argument-through-nested-trait-literals",
      P53Bar.a(_P53P).b(_P53P).s())

class P55Bar is l.P55Foo[l.P55PubH]
  new create() => None
primitive P55Run
  fun apply(env: Env) =>
    _P(env,
      "privacy-private-type-argument-via-alias-from-main-allowed",
      P55Bar.f(l.P55MakeH()))

class P56Bar is l.P56FooH
  new create() => None
primitive P56Run
  fun apply(env: Env) =>
    _P(env,
      "privacy-private-type-argument-written-in-lib",
      P56Bar.f(l.P56MakeH()))

primitive P59Run
  fun apply(env: Env) =>
    _P(env,
      "privacy-private-type-constructed-through-public-alias-allowed",
      l.P59Lib.privileged(l.P59Auth))

class P65Bar is l.P65Foo[l.P65Box[l.P65PubH]]
  new create() => None
primitive P65Run
  fun apply(env: Env) =>
    _P(env,
      "privacy-private-type-in-box-type-argument-from-main-allowed",
      P65Bar.f(l.P65Box[l.P65PubH](l.P65MakeH())))

class P66Bar is l.P66FooBH
  new create() => None
primitive P66Run
  fun apply(env: Env) =>
    _P(env,
      "privacy-private-type-in-box-type-argument-written-in-lib",
      P66Bar.f(l.P66Box[l.P66PubH](l.P66MakeH())))

primitive P67Run
  fun apply(env: Env) =>
    let o = object is l.P67Foo end
    _P(env,
      "privacy-private-type-in-defaults-inherited-by-object-literal",
      o.describe())
    _P(env,
      "privacy-private-type-in-defaults-inherited-by-object-literal",
      o.d2())

class P68Bar is l.P68FooW
  new create() => None
primitive P68Run
  fun apply(env: Env) => _P(env,
    "privacy-private-type-nested-in-inherited-trait-type-argument",
    P68Bar.f(l.P68MakeW()))

primitive _P69MainPriv
  fun y(): String => "main._MainPriv"
primitive P69MyThing
  fun get(): _P69MainPriv => _P69MainPriv
class P69C is l.P69T[P69MyThing]
  new create() => None
primitive P69Run
  fun apply(env: Env) => _P(env,
    "privacy-private-type-reached-through-type-argument",
    P69C.bar(P69MyThing))

primitive _P70MainPriv
  fun y(): String => "main._MainPriv"
primitive P70MyThing
  fun get(): _P70MainPriv => _P70MainPriv
primitive P70Run
  fun apply(env: Env) => _P(env,
    "privacy-private-type-reached-through-type-argument-generic-class",
    l.P70G[P70MyThing].bar(P70MyThing))

primitive P71Run
  fun apply(env: Env) =>
    _P(env,
      "privacy-private-type-through-alias-chain-and-tuple-alias-allowed",
      l.P71MakeH().name())
    (let j, _) = l.P71MakeJ()
    _P(env,
      "privacy-private-type-through-alias-chain-and-tuple-alias-allowed",
      j.name())

class P72Bar is l.P72Mid[l.P72PubH]
  new create() => None
primitive P72Run
  fun apply(env: Env) =>
    _P(env,
      "privacy-private-type-through-intermediate-trait-from-main-allowed",
      P72Bar.f(l.P72Box[l.P72PubH](l.P72MakeH())))

class P73Bar is l.P73MidH
  new create() => None
primitive P73Run
  fun apply(env: Env) =>
    _P(env,
      "privacy-private-type-through-intermediate-trait-written-in-lib",
      P73Bar.f(l.P73Box[l.P73PubH](l.P73MakeH())))

primitive P74Run
  fun apply(env: Env) =>
    _P(env,
      "privacy-private-type-through-public-alias-as-type-argument",
      l.P74Box[l.P74PubH](l.P74MakeH()).show())

class P75Bar is l.P75Foo[l.P75PubH]
  new create() => None
primitive P75Run
  fun apply(env: Env) =>
    _P(env,
      "privacy-private-type-via-alias-argument-allowed-in-inherited-method",
      l.P75Box[l.P75PubH](l.P75MakeH()).show())

class val P76Bar is l.P76Foo[l.P76PubH]
  new val create() => None
  fun show(x: l.P76PubH): String => "bar"
primitive P76Run
  fun apply(env: Env) => _P(env,
    "privacy-private-type-via-alias-in-trait-literal-inherited-method",
    P76Bar.mk().show(l.P76MakeH()))

class val P77Bar is l.P77Foo[l.P77PubH]
  new val create() => None
primitive P77Run
  fun apply(env: Env) => _P(env,
    "privacy-private-type-via-alias-through-second-trait-literal",
    P77Bar.g().h(l.P77MakeH()).show())

class val P78Bar is l.P78Foo[l.P78PubH]
  new val create() => None
primitive P78Run
  fun apply(env: Env) => _P(env,
    "privacy-private-type-via-public-alias-in-inherited-literal-allowed",
    P78Bar.k().g(l.P78MakeH()).show())

primitive P79Run
  fun apply(env: Env) =>
    let x: l.P79PubH = l.P79MakeH()
    _P(env,
      "privacy-private-union-alias-call-in-ordinary-code-allowed",
      x.name())

class val P80Bar is l.P80Foo[l.P80PubH]
  new val create() => None
primitive P80Run
  fun apply(env: Env) => _P(env,
    "privacy-private-union-type-argument-allowed",
    P80Bar.g(l.P80MakeH()).show())

primitive P81Run
  fun apply(env: Env) =>
    let k: l.P81PubK = l.P81MakeK()
    _P(env,
      "privacy-public-field-through-public-alias-allowed",
      k.n.string())

class val P82Bar is l.P82Foo[l.P82H]
  new val create() => None
primitive P82Run
  fun apply(env: Env) => _P(env,
    "privacy-public-type-argument-reaches-lambda-in-trait-literal",
    P82Bar.g(l.P82H).show())
