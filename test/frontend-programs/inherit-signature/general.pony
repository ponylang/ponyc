primitive S01X
  new create() => None
  fun s(): String => "x"
trait S01T1
  fun f[A: S01X val](): String
  fun g[A: S01X val](): A
trait S01T2 is S01T1
  fun f[A: S01X val](): String =>
    let h = {(): String => A.create().s()}
    iftype A <: S01X val then "narrowed " + A.create().s() + " " + h() else "other" end
  fun g[A: S01X val](): A => A.create()
class S01C is S01T2
  new create() => None
primitive S01Run
  fun apply(env: Env) =>
    _P(env,
      "signature-body-from-other-trait-uses-type-parameter-as-value",
      S01C.f[S01X]())
    _P(env,
      "signature-body-from-other-trait-uses-type-parameter-as-value",
      S01C.g[S01X]().s())

trait S02A
  fun f(): U32
trait S02B is S02A
  fun f(): U32 =>
    let aOne: U32 = 1
    let aTwo: U32 = 2
    let aThree: U32 = 3
    let aFour: U32 = 4
    let aFive: U32 = 5
    let aSix: U32 = 6
    aOne + aTwo + aThree + aFour + aFive + aSix
class S02C is S02B
  new create() => None
primitive S02Run
  fun apply(env: Env) => _P(env,
    "signature-body-from-other-trait-with-camel-case-locals",
    S02C.f().string())

trait S03T1
  fun f[A: Stringable val](x: A): String

trait S03T2 is S03T1
  fun f[B: Stringable val](x: B): String => x.string()

trait S03T3 is (S03T1 & S03T2)

class S03C is S03T2

primitive S03Run
  fun apply(env: Env) =>
    _P(env,
      "signature-body-from-other-trait-with-renamed-type-parameter",
      S03C.f[U8](3))

trait S10T[A: Any val]
  fun d(): String => "T default"
  fun d(): String iftype A <: U8 => "T u8"

trait S10S[B: Any val] is S10T[B]
  fun d(): String => "S default"

class S10C is S10S[U8]
  new create() => None

class S10D is S10S[U32]
  new create() => None

primitive S10Run
  fun apply(env: Env) =>
    _P(env,
      "signature-generic-subtrait-overriding-default-keeps-guarded-specialization",
      S10C.d())
    _P(env,
      "signature-generic-subtrait-overriding-default-keeps-guarded-specialization",
      S10D.d())

trait S11A[T: (Unsigned val & Integer[T] val)]
  fun f(): String => "general"
  fun f(): String iftype T <: Unsigned val => T.max_value().string()

trait S11B is S11A[U8]
  fun f(): String => "b-general"

class S11D is S11B
class S11E is S11A[U16]

primitive S11Run
  fun apply(env: Env) =>
    _P(env,
      "signature-generic-subtrait-unguarded-method-overrides-true-guarded-body",
      S11D.f() + " " + S11E.f())

trait S20Foo
  fun mk(): (U8 | None)
  fun f(): USize =>
    let a = [mk()]
    a.push(None)
    a.size()
class S20C is S20Foo
  new create() => None
  fun mk(): U8 => 3
primitive S20Run
  fun apply(env: Env) => _P(env,
    "signature-inherited-array-literal-typed-from-trait-declaration",
    S20C.f().string())

primitive S21Name
  fun apply[X](x: X): String =>
    iftype X <: U64 then "u64" else "other" end
trait S21T
  fun get(): (U64 | None) => None
  fun label(): String =>
    let v =
      match get()
      | let n: U64 => "u64 " + n.string()
      | None => "none"
      end
    S21Name(get()) + " " + v
class val S21O is S21T
  new val create() => None
  fun get(): U64 => 7
primitive S21Run
  fun apply(env: Env) =>
    _P(env,
      "signature-inherited-body-uses-trait-return-type",
      S21O.label())

trait S22T
  fun f[X: Stringable val](x: X): U8 => 0
  fun f[X: Stringable val](x: X): U8 iftype X <: U32 val => 1

class S22C is S22T

primitive S22Run
  fun apply(env: Env) =>
    _P(env,
      "signature-inherited-specialization-selected-by-type-argument",
      S22C.f[U32](1).string() + " " + S22C.f[String]("a").string())

interface S23I1
  fun f[A: Stringable val](x: A): String

class S23C2
  fun f[B: Stringable val](x: B): String => x.string()

primitive S23Run
  fun apply(env: Env) =>
    let i: S23I1 = S23C2
    _P(env,
      "signature-interface-method-type-param-renamed-in-provider",
      i.f[U8](3))

trait S26T
  fun name(): String
  fun describe(): String =>
    let me = this
    me.name() + " " + this.name()

class S26C is S26T
  new create() => None
  fun name(): String => "C"

primitive S26D is S26T
  fun name(): String => "D"

primitive S26Run
  fun apply(env: Env) =>
    _P(env,
      "signature-let-bound-to-this-runs-provider-methods",
      S26C.describe())
    _P(env,
      "signature-let-bound-to-this-runs-provider-methods",
      S26D.describe())

trait S27Foo
  fun mk(): (U8 | String)
  fun f(c: Bool): String =>
    let x = if c then mk() else 1 end
    x.string()
class S27C is S27Foo
  new create() => None
  fun mk(): String => "s"
primitive S27Run
  fun apply(env: Env) =>
    _P(env,
      "signature-literal-in-inherited-body-typed-from-trait-declaration",
      S27C.f(false))
    _P(env,
      "signature-literal-in-inherited-body-typed-from-trait-declaration",
      S27C.f(true))

primitive S28Name
  fun apply[X](x: X): String =>
    iftype X <: U64 then "u64" else "other" end
trait S28T0
  fun get(): (U64 | None) => None
  fun label(): String => S28Name(get())
trait S28S is S28T0
  fun get(): U64 => 1
trait S28M
  fun mk(): S28S val => object val is S28S end
class val S28C is S28M
  new val create() => None
primitive S28Run
  fun apply(env: Env) =>
    _P(env,
      "signature-literal-providing-subtrait-label-typed-by-base-trait",
      S28C.mk().label())

trait S29Decl
  fun f(a: U8, b: U8): U8
trait S29Impl is S29Decl
  fun f(a: U8, b: U8): U8 => {(): U8 => b + 1}()
trait S29Mk
  fun apply(): S29Impl val =>
    object val is S29Impl end
primitive S29Make is S29Mk
primitive S29Run
  fun apply(env: Env) =>
    _P(env,
      "signature-literal-takes-body-from-subtrait-captures-parameter",
      S29Make().f(1, 41).string())

trait S30Decl
  fun f(a: U8, b: U8): U8
trait S30Impl is S30Decl
  fun f(a: U8, b: U8): U8 => b + 1
trait S30Mk
  fun apply(): S30Impl val =>
    object val is S30Impl end
primitive S30Make is S30Mk
primitive S30Run
  fun apply(env: Env) =>
    _P(env,
      "signature-literal-takes-body-from-subtrait-uses-parameters",
      S30Make().f(1, 41).string())

trait S31T[A: Any val]
  fun f(a: A): String =>
    var x = a
    x = (consume x)
    "ok"
  fun g(a: A, b: A): String =>
    var x = a
    x = b
    "ok2"
class S31C is S31T[(U8 | None)]
  new create() => None
primitive S31Run
  fun apply(env: Env) => _P(env,
    "signature-local-inferred-from-type-parameter-assigned-union-member",
    S31C.f(1) + S31C.g(1, None))

trait S32Foo
  fun mk(): (U8 | None)
  fun f(): String =>
    var v = mk()
    v = None
    "ok"
class S32C is S32Foo
  new create() => None
  fun mk(): U8 => 3
primitive S32Run
  fun apply(env: Env) => _P(env,
    "signature-local-typed-from-trait-declaration-assigned-none",
    S32C.f())

trait S33T
  fun get(): (U64 | None)
  fun f(): String =>
    var x = get()
    x = None
    "ok"
class S33C is S33T
  new create() => None
  fun get(): U64 => 1
primitive S33Run
  fun apply(env: Env) => _P(env,
    "signature-local-typed-from-trait-declaration-assigned-none-u64",
    S33C.f())

primitive S34P
trait S34Foo
  fun mk(): (S34P | None)
  fun mk3(): (S34P | None)
  fun f(): String =>
    var v = mk()
    v = mk3()
    if v is None then "none" else "p" end
class S34C is S34Foo
  new create() => None
  fun mk(): S34P => S34P
  fun mk3(): None => None
primitive S34Run
  fun apply(env: Env) => _P(env,
    "signature-local-typed-from-trait-declaration-reassigned",
    S34C.f())

class S35C[Z: Stringable val]
  fun f[A: Z](x: A): Z => x

primitive S35Run
  fun apply(env: Env) =>
    _P(env,
      "signature-method-type-param-bounded-by-class-type-param",
      S35C[String].f[String]("ok"))

trait S36T[B: Stringable val]
  fun f[A: B](x: A): B => x

class S36C[Z: Stringable val] is S36T[Z]

primitive S36Run
  fun apply(env: Env) =>
    _P(env,
      "signature-method-type-parameter-bound-by-trait-argument-parameter",
      S36C[String].f[String]("ok"))

trait S51Foo
  fun g(): U8 ?
  fun f(): U8 ? => g()?
class S51C is S51Foo
  new create() => None
  fun g(): U8 => 7
primitive S51Run
  fun apply(env: Env) => try _P(env,
    "signature-partial-default-calls-override-that-is-not-partial",
    S51C.f()?.string()) end

class S52Res
  let _env: Env
  new create(env: Env) => _env = env
  fun dispose() => _P(_env,
    "signature-provided-with-block-disposes-on-error",
    "disposed")

primitive S52Fail
  fun apply(b: Bool): U8 ? => if b then error else 1 end

trait S52T
  fun f(env: Env, b: Bool): U8 ? =>
    with r = S52Res(env) do
      S52Fail(b)?
    end

class S52C is S52T
  new create() => None

primitive S52Run
  fun apply(env: Env) =>
    try S52C.f(env, false)?; _P(env,
      "signature-provided-with-block-disposes-on-error",
      "ok") end
    try S52C.f(env, true)? else _P(env,
      "signature-provided-with-block-disposes-on-error",
      "errored") end

trait S59D0[X: Any val]
trait S59A1[X: Any val] is S59D0[X]
trait S59B1[X: Any val] is S59D0[X]
trait S59D1[X: Any val] is (S59A1[X] & S59B1[X])
trait S59A2[X: Any val] is S59D1[X]
trait S59B2[X: Any val] is S59D1[X]
trait S59D2[X: Any val] is (S59A2[X] & S59B2[X])
trait S59A3[X: Any val] is S59D2[X]
trait S59B3[X: Any val] is S59D2[X]
trait S59D3[X: Any val] is (S59A3[X] & S59B3[X])
trait S59A4[X: Any val] is S59D3[X]
trait S59B4[X: Any val] is S59D3[X]
trait S59D4[X: Any val] is (S59A4[X] & S59B4[X])
trait S59A5[X: Any val] is S59D4[X]
trait S59B5[X: Any val] is S59D4[X]
trait S59D5[X: Any val] is (S59A5[X] & S59B5[X])
trait S59A6[X: Any val] is S59D5[X]
trait S59B6[X: Any val] is S59D5[X]
trait S59D6[X: Any val] is (S59A6[X] & S59B6[X])
trait S59A7[X: Any val] is S59D6[X]
trait S59B7[X: Any val] is S59D6[X]
trait S59D7[X: Any val] is (S59A7[X] & S59B7[X])
trait S59A8[X: Any val] is S59D7[X]
trait S59B8[X: Any val] is S59D7[X]
trait S59D8[X: Any val] is (S59A8[X] & S59B8[X])
trait S59A9[X: Any val] is S59D8[X]
trait S59B9[X: Any val] is S59D8[X]
trait S59D9[X: Any val] is (S59A9[X] & S59B9[X])
trait S59A10[X: Any val] is S59D9[X]
trait S59B10[X: Any val] is S59D9[X]
trait S59D10[X: Any val] is (S59A10[X] & S59B10[X])
trait S59A11[X: Any val] is S59D10[X]
trait S59B11[X: Any val] is S59D10[X]
trait S59D11[X: Any val] is (S59A11[X] & S59B11[X])
trait S59A12[X: Any val] is S59D11[X]
trait S59B12[X: Any val] is S59D11[X]
trait S59D12[X: Any val] is (S59A12[X] & S59B12[X])
trait S59A13[X: Any val] is S59D12[X]
trait S59B13[X: Any val] is S59D12[X]
trait S59D13[X: Any val] is (S59A13[X] & S59B13[X])
trait S59A14[X: Any val] is S59D13[X]
trait S59B14[X: Any val] is S59D13[X]
trait S59D14[X: Any val] is (S59A14[X] & S59B14[X])
trait S59A15[X: Any val] is S59D14[X]
trait S59B15[X: Any val] is S59D14[X]
trait S59D15[X: Any val] is (S59A15[X] & S59B15[X])
trait S59A16[X: Any val] is S59D15[X]
trait S59B16[X: Any val] is S59D15[X]
trait S59D16[X: Any val] is (S59A16[X] & S59B16[X])
trait S59A17[X: Any val] is S59D16[X]
trait S59B17[X: Any val] is S59D16[X]
trait S59D17[X: Any val] is (S59A17[X] & S59B17[X])
trait S59A18[X: Any val] is S59D17[X]
trait S59B18[X: Any val] is S59D17[X]
trait S59D18[X: Any val] is (S59A18[X] & S59B18[X])
trait S59A19[X: Any val] is S59D18[X]
trait S59B19[X: Any val] is S59D18[X]
trait S59D19[X: Any val] is (S59A19[X] & S59B19[X])
trait S59A20[X: Any val] is S59D19[X]
trait S59B20[X: Any val] is S59D19[X]
trait S59D20[X: Any val] is (S59A20[X] & S59B20[X])
trait S59A21[X: Any val] is S59D20[X]
trait S59B21[X: Any val] is S59D20[X]
trait S59D21[X: Any val] is (S59A21[X] & S59B21[X])
trait S59A22[X: Any val] is S59D21[X]
trait S59B22[X: Any val] is S59D21[X]
trait S59D22[X: Any val] is (S59A22[X] & S59B22[X])
trait S59A23[X: Any val] is S59D22[X]
trait S59B23[X: Any val] is S59D22[X]
trait S59D23[X: Any val] is (S59A23[X] & S59B23[X])
trait S59A24[X: Any val] is S59D23[X]
trait S59B24[X: Any val] is S59D23[X]
trait S59D24[X: Any val] is (S59A24[X] & S59B24[X])
trait S59A25[X: Any val] is S59D24[X]
trait S59B25[X: Any val] is S59D24[X]
trait S59D25[X: Any val] is (S59A25[X] & S59B25[X])
trait S59A26[X: Any val] is S59D25[X]
trait S59B26[X: Any val] is S59D25[X]
trait S59D26[X: Any val] is (S59A26[X] & S59B26[X])
trait S59A27[X: Any val] is S59D26[X]
trait S59B27[X: Any val] is S59D26[X]
trait S59D27[X: Any val] is (S59A27[X] & S59B27[X])
trait S59A28[X: Any val] is S59D27[X]
trait S59B28[X: Any val] is S59D27[X]
trait S59D28[X: Any val] is (S59A28[X] & S59B28[X])
trait S59A29[X: Any val] is S59D28[X]
trait S59B29[X: Any val] is S59D28[X]
trait S59D29[X: Any val] is (S59A29[X] & S59B29[X])
trait S59A30[X: Any val] is S59D29[X]
trait S59B30[X: Any val] is S59D29[X]
trait S59D30[X: Any val] is (S59A30[X] & S59B30[X])
trait S59A31[X: Any val] is S59D30[X]
trait S59B31[X: Any val] is S59D30[X]
trait S59D31[X: Any val] is (S59A31[X] & S59B31[X])
trait S59A32[X: Any val] is S59D31[X]
trait S59B32[X: Any val] is S59D31[X]
trait S59D32[X: Any val] is (S59A32[X] & S59B32[X])
trait S59A33[X: Any val] is S59D32[X]
trait S59B33[X: Any val] is S59D32[X]
trait S59D33[X: Any val] is (S59A33[X] & S59B33[X])
trait S59A34[X: Any val] is S59D33[X]
trait S59B34[X: Any val] is S59D33[X]
trait S59D34[X: Any val] is (S59A34[X] & S59B34[X])
trait S59A35[X: Any val] is S59D34[X]
trait S59B35[X: Any val] is S59D34[X]
trait S59D35[X: Any val] is (S59A35[X] & S59B35[X])
trait S59A36[X: Any val] is S59D35[X]
trait S59B36[X: Any val] is S59D35[X]
trait S59D36[X: Any val] is (S59A36[X] & S59B36[X])
trait S59A37[X: Any val] is S59D36[X]
trait S59B37[X: Any val] is S59D36[X]
trait S59D37[X: Any val] is (S59A37[X] & S59B37[X])
trait S59A38[X: Any val] is S59D37[X]
trait S59B38[X: Any val] is S59D37[X]
trait S59D38[X: Any val] is (S59A38[X] & S59B38[X])
trait S59A39[X: Any val] is S59D38[X]
trait S59B39[X: Any val] is S59D38[X]
trait S59D39[X: Any val] is (S59A39[X] & S59B39[X])
trait S59A40[X: Any val] is S59D39[X]
trait S59B40[X: Any val] is S59D39[X]
trait S59D40[X: Any val] is (S59A40[X] & S59B40[X])
trait S59A41[X: Any val] is S59D40[X]
trait S59B41[X: Any val] is S59D40[X]
trait S59D41[X: Any val] is (S59A41[X] & S59B41[X])
trait S59A42[X: Any val] is S59D41[X]
trait S59B42[X: Any val] is S59D41[X]
trait S59D42[X: Any val] is (S59A42[X] & S59B42[X])
trait S59A43[X: Any val] is S59D42[X]
trait S59B43[X: Any val] is S59D42[X]
trait S59D43[X: Any val] is (S59A43[X] & S59B43[X])
trait S59A44[X: Any val] is S59D43[X]
trait S59B44[X: Any val] is S59D43[X]
trait S59D44[X: Any val] is (S59A44[X] & S59B44[X])

trait S59T[X: Any val]
  fun m0(): U8 => 0
  fun m1(): U8 => 1
  fun m2(): U8 => 2
  fun m3(): U8 => 3
  fun m4(): U8 => 4
  fun m5(): U8 => 5
  fun m6(): U8 => 6
  fun m7(): U8 => 7
  fun m8(): U8 => 8
  fun m9(): U8 => 9
  fun m10(): U8 => 10
  fun m11(): U8 => 11
  fun m12(): U8 => 12
  fun m13(): U8 => 13
  fun m14(): U8 => 14
  fun m15(): U8 => 15
  fun m16(): U8 => 16
  fun m17(): U8 => 17
  fun m18(): U8 => 18
  fun m19(): U8 => 19

class S59C is (S59D44[U8] & S59T[U8])
  new create() => None

primitive S59Run
  fun apply(env: Env) => _P(env,
    "signature-trait-found-after-deep-diamond-in-provides",
    S59C.m3().string())

primitive S60Name
  fun apply[X](): String =>
    iftype X <: U8 then "u8" else "other" end

trait S60T[A: Any val]
  fun hello(): String => "h"
  fun greet(): String => hello()
  fun label(): String => S60Name[A]()

trait S60S1 is S60T[U8]
trait S60S3 is S60T[U8]
trait S60S2 is S60T[String]

class S60C1 is (S60S1 & S60S3)
  new create() => None

class S60C2 is (S60S2 & S60S3)
  new create() => None
  fun hello(): String => "own-h"
  fun greet(): String => "own-g"
  fun label(): String => "own"

primitive S60Run
  fun apply(env: Env) =>
    _P(env,
      "signature-trait-provided-twice-accepted",
      S60C1.label() + " " + S60C2.hello() + " " + S60C2.greet() + " " +
      S60C2.label())

trait S61T1
  fun f[X: Any val, Y: Any val](x: X, y: Y): U8
trait S61T2 is S61T1
  fun f[Y: Any val, X: Any val](x: Y, y: X): U8 => 3
trait S61T3 is (S61T1 & S61T2)
class S61C is S61T2
primitive S61Run
  fun apply(env: Env) => _P(env,
    "signature-type-parameters-named-in-other-order-between-traits",
    S61C.f[U8, String](1, "a").string())

primitive S62X
  new create() => None
  fun s(): String => "x"
primitive S62Y
  new create() => None
  fun s(): String => "y"
trait S62T1
  fun f[P: S62X val, Q: S62Y val](): String
trait S62T2 is S62T1
  fun f[Q: S62X val, P: S62Y val](): String =>
    let h = {(): String => Q.create().s()}
    h()
trait S62T3 is (S62T1 & S62T2)
class S62C is S62T2
  new create() => None
primitive S62Run
  fun apply(env: Env) =>
    _P(env,
      "signature-type-parameters-swap-names-between-traits-used-in-lambda",
      S62C.f[S62X, S62Y]())

trait S63T
  fun name(): String
  fun ref swap(o: S63T ref): String =>
    var me = this
    let first = me.name()
    me = o
    first + " " + me.name()

class S63C is S63T
  new create() => None
  fun name(): String => "C"

class S63E is S63T
  new create() => None
  fun name(): String => "E"

primitive S63Run
  fun apply(env: Env) =>
    _P(env,
      "signature-var-bound-to-this-keeps-trait-type",
      S63C.swap(S63E))
    _P(env,
      "signature-var-bound-to-this-keeps-trait-type",
      S63E.swap(S63C))
