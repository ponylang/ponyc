class val N001MyVal
  new val create() => None

trait N001T[A: Any val, B: Any val]
  fun describe(a: A, b: B): String => "opaque"
  fun describe(a: A, b: B): String iftype A <: Stringable val and B <: Stringable val => a.string() + " " + b.string()

class N001C1 is N001T[U32, N001MyVal]
class N001C2 is N001T[U32, U32]

primitive N001Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-and-guard-false-on-second-part-for-one-class",
      N001C1.describe(7, N001MyVal))
    _P(env,
      "narrowing-and-guard-false-on-second-part-for-one-class",
      N001C2.describe(7, 8))

class val N041MyVal
  new val create() => None

trait N041T[A: Any val]
  fun describe(a: A): String => "opaque"
  fun describe(a: A): String iftype A <: Stringable val => a.string()

class N041C1 is N041T[N041MyVal]
class N041C2 is N041T[U32]

primitive N041Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-guarded-specialization-cannot-run-for-one-class",
      N041C1.describe(N041MyVal))
    _P(env,
      "narrowing-guarded-specialization-cannot-run-for-one-class",
      N041C2.describe(7))

trait N108Foo[A: Any val]
  fun mk(): (A | U8)
  fun f(): String =>
    match mk()
    | let u: U8 => "u"
    | let a: A => "a"
    end
class N108C is N108Foo[U8]
  fun mk(): (U8 | U8) => U8(1)
primitive N108Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-match-duplicate-type-param-case-named-class",
      N108C.f())

trait N109Foo
  fun mk(): (U8 | None)
  fun f(): String =>
    match mk()
    | let u: U8 => return "u"
    end
    "none"
class N109C is N109Foo
  new create() => None
  fun mk(): U8 => 7
primitive N109Run
  fun apply(env: Env) => _P(env,
    "narrowing-match-exhaustive-in-inherited-method-leaves-later-code-reachable",
    N109C.f())

trait N110Foo
  fun mk(): (U8 | None)
  fun f(): String =>
    match mk()
    | let u: U8 => u.string()
    | None => "none"
    end
class N110C is N110Foo
  new create() => None
  fun mk(): U8 => 7
primitive N110Run
  fun apply(env: Env) => _P(env,
    "narrowing-match-none-case-cannot-run-after-override",
    N110C.f())

class N111G[A: (U8 val | String val)]
  fun f(x: A): (String | None) =>
    match x
    | let u: U8 => "u"
    | let s: String => s
    end

primitive N111Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-match-on-constrained-type-param-generic-class",
      N111G[U8].f(3).string())

interface N112Foo[A: (U8 val | String val)]
  fun f(x: A): (String | None) =>
    match x
    | let u: U8 => "u"
    | let s: String => s
    end

primitive N112Run
  fun apply(env: Env) =>
    let o = object is N112Foo[U8] end
    _P(env,
      "narrowing-match-on-constrained-type-param-interface-object-literal",
      o.f(3).string())

trait N113Foo[A: (U8 val | String val)]
  fun f(x: A): (String | None) =>
    match x
    | let u: U8 => "u"
    | let s: String => s
    end

class N113C is N113Foo[U8]
  new create() => None

primitive N113Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-match-on-constrained-type-param-trait-named-class",
      N113C.f(3).string())

trait N114Foo[A: (U8 val | String val)]
  fun f(x: A): (String | None) =>
    match x
    | let u: U8 => "u"
    | let s: String => s
    end

primitive N114Run
  fun apply(env: Env) =>
    let o = object is N114Foo[U8] end
    _P(env,
      "narrowing-match-on-constrained-type-param-trait-object-literal",
      o.f(3).string())

primitive N115P is Equatable[N115P]
  fun string(): String => "P"

primitive N115Q
  fun string(): String => "Q"

primitive N115Run
  fun apply(env: Env) =>
    let x: (N115P | N115Q) = N115P
    let s = match x
    | N115P => "P"
    | let q: N115Q => q.string()
    end
    _P(env,
      "narrowing-match-on-primitive-with-provided-eq",
      s)

primitive N116Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-match-on-this-impossible-for-class",
      N116C.f())

trait N116T
  fun f(): String =>
    match this
    | let d: N116D box => "D"
    else "other" end

class N116D is N116T
class N116C is N116T

primitive N117Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-match-on-this-impossible-in-object-literal",
      N117Make().f())

primitive N117Make
  fun apply(): N117T val => object val is N117T end

trait N117T
  fun f(): String =>
    match this
    | let d: N117D box => "D"
    else "other" end

class N117D is N117T

trait N118Foo[A: Any val]
  fun f(): String =>
    let x: (A | None) = None
    match x
    | let a: A => "a"
    else "none" end
primitive N118Run
  fun apply(env: Env) =>
    let o = object is N118Foo[U8] end
    _P(env,
      "narrowing-match-on-type-param-union-object-literal",
      o.f())

trait N119Foo[A: Any val]
  fun mk(): (A | U8)
  fun f(): String =>
    match mk()
    | let u: U8 => "u"
    | let a: A => "a"
    end
primitive N119Run
  fun apply(env: Env) =>
    let o = object is N119Foo[String] fun mk(): (String | U8) => U8(1) end
    _P(env,
      "narrowing-match-type-param-case-object-literal-override",
      o.f())

trait N120T
  fun f(x: (U8 | String)): String =>
    let r = match x | let u: U8 => "u" end
    match r | None => "none" | let s: String => s end
class N120C is N120T
  new create() => None
primitive N120Run
  fun apply(env: Env) => _P(env,
    "narrowing-match-without-else-in-inherited-body-gives-none",
    N120C.f("s")); _P(env,
    "narrowing-match-without-else-in-inherited-body-gives-none",
    N120C.f(U8(1)))

class val N144MyVal
  new val create() => None

trait N144T[A: Any val]
  fun describe(a: A): String => "opaque"
  fun describe(a: A): String iftype A <: U8 val or A <: U16 val => a.string()

class N144C1 is N144T[N144MyVal]
class N144C2 is N144T[U16]

primitive N144Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-or-guard-false-for-one-class",
      N144C1.describe(N144MyVal))
    _P(env,
      "narrowing-or-guard-false-for-one-class",
      N144C2.describe(7))
