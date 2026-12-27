class A01G[A: (U8 val | String val)]
  fun f(x: A): (String | None) =>
    match x
    | let u: U8 => "u"
    end

class A01C2
  new create() => None

primitive A01Run
  fun apply(env: Env) =>
    match A01G[String].f("x")
    | None => _P(env,
      "diagnostics-generic-class-match-falls-through-to-none",
      "none")
    | let s: String => _P(env,
      "diagnostics-generic-class-match-falls-through-to-none",
      "str " + s)
    end

primitive A02Other

trait A02T
  fun same(x: A02Other): Bool => this is x

primitive A02P is A02T

primitive A02Run
  fun apply(env: Env) => _P(env,
    "diagnostics-identity-on-this-with-other-type-accepted-in-provider",
    A02P.same(A02Other).string())

trait A03Foo
  fun mk(): (U8 | String)
  fun f(): String =>
    try (mk() as String) else "notstr" end
class A03C is A03Foo
  new create() => None
  fun mk(): U8 => 3
primitive A03Run
  fun apply(env: Env) => _P(env,
    "diagnostics-inherited-as-cast-cannot-succeed-compiles",
    A03C.f())

trait A04Foo
  fun mk(): (U8 | None)
  fun f(): U8 => try mk() as U8 else 0 end
class A04C is A04Foo
  new create() => None
  fun mk(): U8 => 7
primitive A04Run
  fun apply(env: Env) => _P(env,
    "diagnostics-inherited-cast-to-same-type-is-not-an-error",
    A04C.f().string())

interface A05I[A: Any val]
  fun f(x: A): String => try (x as Stringable val).string() else "no" end
class A05C is A05I[U8]
  new create() => None
primitive A05Run
  fun apply(env: Env) => _P(env,
    "diagnostics-inherited-cast-to-subtype-is-not-an-error-interface",
    A05C.f(7))

trait A06T[A: Any val]
  fun f(x: A): String => try (x as Stringable val).string() else "no" end
class A06C is A06T[U8]
  new create() => None
primitive A06Run
  fun apply(env: Env) => _P(env,
    "diagnostics-inherited-cast-to-subtype-is-not-an-error-trait",
    A06C.f(7))

trait A07T[A: Any val]
  fun f(x: (A | None)): U8 =>
    match \exhaustive\ x
    | let a: A => 1
    | None => 0
    end
class A07C is A07T[(U8 | None)]
  new create() => None
primitive A07Run
  fun apply(env: Env) => _P(env,
    "diagnostics-inherited-exhaustive-match-overlapping-type-arg",
    A07C.f(None).string())

class A08A1
  new create() => None
class A08B1
  new create() => None
trait A08Foo
  fun mk(): (A08A1 | A08B1)
  fun f(b: A08B1): String => if mk() is b then "same" else "diff" end
class A08C is A08Foo
  new create() => None
  fun mk(): A08A1 => A08A1
primitive A08Run
  fun apply(env: Env) => _P(env,
    "diagnostics-inherited-identity-check-disjoint-classes-not-error",
    A08C.f(A08B1))

trait A09Foo
  fun mk(): (U8 | None)
  fun f(): String => if mk() is None then "none" else "some" end
class A09C is A09Foo
  new create() => None
  fun mk(): U8 => 3
primitive A09Run
  fun apply(env: Env) => _P(env,
    "diagnostics-inherited-identity-check-with-none-is-not-an-error",
    A09C.f())

trait A10T
  fun get(): Any box
  fun f(): String =>
    match get()
    | let s: Stringable box => s.string()
    else "o" end
class A10C is A10T
  new create() => None
  fun get(): (String val | Array[U8] ref) => "x"
primitive A10Run
  fun apply(env: Env) => _P(env,
    "diagnostics-inherited-match-box-pattern-after-narrower-return",
    A10C.f())

interface A11Foo[A: (U8 val | String val)]
  fun f(x: A): (String | None) =>
    match x
    | let u: U8 => "u"
    | let s: String => s
    end

class A11C is A11Foo[U8]
  new create() => None

primitive A11Run
  fun apply(env: Env) =>
    _P(env,
      "diagnostics-inherited-match-case-on-type-argument-not-an-error",
      A11C.f(3).string())

trait A12Foo
  fun mk(): (U8 | None)
  fun f(): String =>
    match mk()
    | let u: U8 => u.string()
    else "other" end
class A12C is A12Foo
  new create() => None
  fun mk(): U8 => 3
primitive A12Run
  fun apply(env: Env) => _P(env,
    "diagnostics-inherited-match-else-unneeded-after-override",
    A12C.f())

trait A13Foo
  fun mk(): (U8 | None)
  fun f(): String =>
    match mk()
    | let u: U8 => u.string()
    else
      "none"
    end
class A13C is A13Foo
  new create() => None
  fun mk(): U8 => 7
primitive A13Run
  fun apply(env: Env) => _P(env,
    "diagnostics-inherited-match-else-unneeded-multiline",
    A13C.f())

trait A14T
  fun foo(): (U8 | None)
  fun bar(): String =>
    match foo() | let u: U8 => "u8 " + u.string() else "none" end
class A14C is A14T
  new create() => None
  fun foo(): U8 => 3
primitive A14Run
  fun apply(env: Env) => _P(env,
    "diagnostics-inherited-match-else-unneeded-union-return",
    A14C.bar())

trait A15Foo[A: (U8 val | String val)]
  fun f(x: A): String =>
    let r = match x
    | let u: U8 => "u"
    end
    r.string() + " " + (if r is None then "isnone" else "notnone" end)

class A15C is A15Foo[String]
  new create() => None

primitive A15Run
  fun apply(env: Env) =>
    _P(env,
      "diagnostics-inherited-match-falls-through-result-is-none",
      A15C.f("x"))

trait A16Foo[A: (U8 val | String val)]
  fun f(x: A): (String | None) =>
    match x
    | let u: U8 => "u"
    end

class A16C is A16Foo[String]
  new create() => None

primitive A16Run
  fun apply(env: Env) =>
    match A16C.f("x")
    | None => _P(env,
      "diagnostics-inherited-match-falls-through-to-none",
      "none")
    | let s: String => _P(env,
      "diagnostics-inherited-match-falls-through-to-none",
      "str " + s)
    end

trait A17Foo
  fun mk(): (U8 | None)
  fun f(): String =>
    match mk()
    | None => "none"
    | let u: U8 => u.string()
    end
class A17C is A17Foo
  new create() => None
  fun mk(): U8 => 3
primitive A17Run
  fun apply(env: Env) => _P(env,
    "diagnostics-inherited-match-none-case-cannot-match",
    A17C.f())

trait A18Foo
  fun f(): String =>
    match this
    | let s: Stringable box => s.string()
    else "plain" end
class A18C is A18Foo
  new create() => None
primitive A18Run
  fun apply(env: Env) => _P(env,
    "diagnostics-inherited-match-on-this-case-cannot-match",
    A18C.f())

primitive A19P
trait A19Foo[A: Any val]
  fun mk(): A
  fun f(x: (A | U8)): String =>
    match x
    | let s: Stringable val => s.string()
    else
      "other"
    end
class A19Baz is A19Foo[A19P]
  new create() => None
  fun mk(): A19P => A19P
primitive A19Run
  fun apply(env: Env) => _P(env,
    "diagnostics-inherited-match-on-type-arg-union-keeps-else",
    A19Baz.f(A19P)); _P(env,
    "diagnostics-inherited-match-on-type-arg-union-keeps-else",
    A19Baz.f(3))

trait A20T
  fun get(): Any tag
  fun f(): String =>
    match get()
    | let s: Main tag => "main"
    else "o" end
class A20C is A20T
  new create() => None
  fun get(): (String val | String ref) => String
primitive A20Run
  fun apply(env: Env) => _P(env,
    "diagnostics-inherited-match-tag-pattern-cannot-match",
    A20C.f())

interface A21I
  fun g(): U8 ?
  fun f(): U8 ? => g()?
class A21C is A21I
  new create() => None
  fun g(): U8 => 1
primitive A21Run
  fun apply(env: Env) => try _P(env,
    "diagnostics-inherited-partial-call-to-non-partial-not-an-error",
    A21C.f()?.string()) end

trait A22T
  fun g(): U8 ?
  fun f(): U8 ? => g()?
class A22C is A22T
  new create() => None
  fun g(): U8 => 1
primitive A22Run
  fun apply(env: Env) => try _P(env,
    "diagnostics-inherited-partial-call-to-nonpartial-override",
    A22C.f()?.string()) end

interface A23Foo
  fun g(): U8 ?
  fun f(): U8 ? => g()?
class A23C is A23Foo
  new create() => None
  fun g(): U8 => 7
primitive A23Run
  fun apply(env: Env) => try _P(env,
    "diagnostics-inherited-question-mark-on-non-partial-call-not-error",
    A23C.f()?.string()) end

trait A24Foo
  fun mk(): U8 ?
  fun f(): U8 => try mk()? else 0 end
class A24C is A24Foo
  fun mk(): U8 => 3
primitive A24Run
  fun apply(env: Env) =>
    let o = A24C
    _P(env,
      "diagnostics-inherited-try-that-cannot-error-is-not-an-error",
      o.f().string())

interface A25Foo
  fun g(): U8 ?
  fun f(): U8 => try g()? else 0 end

class A25C is A25Foo
  new create() => None
  fun g(): U8 => 7

primitive A25Run
  fun apply(env: Env) =>
    _P(env,
      "diagnostics-inherited-try-that-cannot-error-not-error-interface",
      A25C.f().string())

trait A26Foo
  fun g(): U8 ?
  fun f(): U8 => try g()? else 0 end

class A26C is A26Foo
  new create() => None
  fun g(): U8 => 7

primitive A26Run
  fun apply(env: Env) =>
    _P(env,
      "diagnostics-inherited-try-that-cannot-error-not-error-trait",
      A26C.f().string())

interface A27Foo
  fun mk(): (U8 | None)
  fun f(): String =>
    match mk()
    | let u: U8 => u.string()
    | None => "none"
    end
class A27C is A27Foo
  new create() => None
  fun mk(): U8 => 7
primitive A27Run
  fun apply(env: Env) => _P(env,
    "diagnostics-inherited-unmatchable-last-pattern-not-an-error",
    A27C.f())

interface A28Foo
  fun mk(): (U8 | None)
  fun f(): String =>
    match mk()
    | None => "none"
    | let u: U8 => u.string()
    end
class A28C is A28Foo
  new create() => None
  fun mk(): U8 => 3
primitive A28Run
  fun apply(env: Env) => _P(env,
    "diagnostics-inherited-unmatchable-pattern-is-not-an-error-interface",
    A28C.f())

interface A29I[A: Any val]
  fun f(x: (A | None)): U8 =>
    match \exhaustive\ x
    | let a: A => 1
    | None => 0
    end
class A29C is A29I[(U8 | None)]
  new create() => None
primitive A29Run
  fun apply(env: Env) => _P(env,
    "diagnostics-inherited-unreachable-match-case-is-not-an-error",
    A29C.f(None).string())

interface A30Foo
  fun mk(): (U8 | None)
  fun f(): String =>
    match mk()
    | let u: U8 => u.string()
    else "other" end
class A30C is A30Foo
  new create() => None
  fun mk(): U8 => 3
primitive A30Run
  fun apply(env: Env) => _P(env,
    "diagnostics-inherited-unreachable-match-else-is-not-an-error",
    A30C.f())

interface A31Foo
  fun mk(): (U8 | None)
  fun f(): String =>
    match mk()
    | let u: U8 => u.string()
    else
      "none"
    end
class A31C is A31Foo
  new create() => None
  fun mk(): U8 => 7
primitive A31Run
  fun apply(env: Env) => _P(env,
    "diagnostics-inherited-unreachable-match-else-not-error-interface",
    A31C.f())

trait val A32Foo
  fun mk(): (U8 | None)
  fun val f(): String =>
    let g = {()(me = this): String => match me.mk() | None => "none" | let u: U8 => u.string() end}
    g()
class val A32C is A32Foo
  new val create() => None
  fun mk(): U8 => 3
primitive A32Run
  fun apply(env: Env) => _P(env,
    "diagnostics-lambda-in-inherited-body-unmatchable-pattern-not-error",
    A32C.f())

trait A33Foo[A: (U8 val | String val)]
  fun f(x: A): (String | None) =>
    let g = {(): (String | None) =>
      match x
      | let u: U8 => "u"
      | let s: String => s
      end}
    g()

class A33C is A33Foo[U8]
  new create() => None

primitive A33Run
  fun apply(env: Env) =>
    _P(env,
      "diagnostics-lambda-in-inherited-body-unreachable-match-case-ok",
      A33C.f(3).string())

trait A34Foo
  fun g(): U8 ?
  fun f(): U8 =>
    let me: A34Foo box = this
    let h = {()(me): U8 ? => me.g()?}
    try h()? else 0 end
class A34C is A34Foo
  new create() => None
  fun g(): U8 => 7
primitive A34Run
  fun apply(env: Env) => _P(env,
    "diagnostics-try-around-partial-lambda-in-inherited-default",
    A34C.f().string())
