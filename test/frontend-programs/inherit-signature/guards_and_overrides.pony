type S12Small is (U8 | U16)

trait S12U
  fun g[A: Any val](a: A): U8 => 0
  fun g[A: Any val](a: A): U8 iftype A <: (U8 | U16 | U32) => 1

class S12D is S12U
  fun g[A: Any val](a: A): U8 iftype A <: (S12Small | U32) => 2

primitive S12Run
  fun apply(env: Env) =>
    let u: S12U = S12D
    _P(env,
      "signature-guard-alias-inside-union-matches-flat-union",
      S12D.g[U32](1).string() + " " + u.g[U32](1).string())

type S13L is (None | Array[S13L] val)
trait S13Group[A: Any val]
  fun check(): U64 => 10
  fun check(): U64 iftype A <: S13L => 20
class S13C[A: Any val] is S13Group[A]
  fun check(): U64 iftype A <: S13L => 40
primitive S13Run
  fun apply(env: Env) =>
    _P(env,
      "signature-guard-names-recursive-alias",
      S13C[U8].check().string())

trait S14U
  fun g[A: Any val](a: A): U8 => 0
  fun g[A: Any val](a: A): U8 iftype A <: (U32 val | U8 val) => 1

class S14D is S14U
  fun g[A: Any val](a: A): U8 iftype A <: (U8 val | U32 val) => 2

primitive S14Run
  fun apply(env: Env) =>
    let u: S14U = S14D
    _P(env,
      "signature-guard-union-members-in-other-order",
      S14D.g[U32](1).string() + " " + u.g[U32](1).string())

trait S15U
  fun g[A: Any val](a: A): U8 => 0
  fun g[A: Any val](a: A): U8 iftype A <: (U32 val | U64 val) => 1

class S15D is S15U
  fun g[A: Any val](a: A): U8 iftype A <: (U32 val | U32 val | U64 val) => 2

primitive S15Run
  fun apply(env: Env) =>
    let u: S15U = S15D
    _P(env,
      "signature-guard-union-repeated-member-matches-union-without-it",
      S15D.g[U32](1).string() + " " + u.g[U32](1).string())

trait S16T[R: Any val]
  fun f[X: Any val](x: X, r: R): String => "d"
  fun f[X: Any val](x: X, r: R): String iftype R <: U32 val => "R" + r.string()

primitive S16Make
  fun apply[Q: Any val](): S16T[Q] val => object val is S16T[Q] end

primitive S16Run
  fun apply(env: Env) =>
    _P(env,
      "signature-guarded-specialization-chosen-per-object-literal-type",
      S16Make[U32]().f[U8](1, 2) + S16Make[U8]().f[U32](3, 4))

trait S17T[R: Any val]
  fun f[X: Any val](x: X, r: R): String => "d"
  fun f[X: Any val](x: X, r: R): String iftype R <: U32 val => "R" + r.string()
trait S17Mk
  fun apply[Q: Any val](): S17T[Q] val => object val is S17T[Q] end
primitive S17Make is S17Mk
primitive S17Run
  fun apply(env: Env) =>
    _P(env,
      "signature-guarded-specialization-inherited-by-trait-literal",
      S17Make[U32]().f[U8](1, 2) + S17Make[U8]().f[U32](3, 4))

trait S18T[R: Any val]
  fun f[X: Any val](x: X, r: R): String => "d"
  fun f[X: Any val](x: X, r: R): String iftype R <: U32 val => "R" + r.string()
trait S18Mk
  fun apply[Q: Any val](): S18T[Q] val =>
    object val is S18T[Q]
      fun f[X: Any val](x: X, r: Q): String => "own"
    end
primitive S18Make is S18Mk
primitive S18Run
  fun apply(env: Env) =>
    _P(env,
      "signature-guarded-specialization-with-default-overridden-in-trait-literal",
      S18Make[U32]().f[U8](1, 2) + " " + S18Make[U8]().f[U32](3, 4))

trait S19T[A: Any val, B: Any val]
  fun f(): U8 => 0
  fun f(): U8 iftype A <: U8 val => 1
  fun f(): U8 iftype B <: U8 val => 2

class S19C[X: Any val] is S19T[X, X]
  new create() => None

primitive S19Run
  fun apply(env: Env) =>
    _P(env,
      "signature-guards-overlapping-only-after-substitution-not-an-error",
      S19C[U8].f().string() + " " + S19C[String].f().string())

primitive S49Run
  fun apply(env: Env) =>
    _P(env,
      "signature-override-of-two-inherited-bodies-declaring-locals",
      S49C0.m0())

trait S49T0
  fun m0(): String =>
    let s = "a"
    s

trait S49T1
  fun m0(): String =>
    let s = "b"
    s

trait S49T2 is (S49T0 & S49T1)

class S49C0 is S49T2
  new create() => None
  fun m0(): String => "c"

type S50Num is U32

trait S50U
  fun g[A: Any val](a: A): U8 => 0
  fun g[A: Any val](a: A): U8 iftype A <: U32 val => 1

class S50D is S50U
  fun g[A: Any val](a: A): U8 iftype A <: S50Num val => 2

primitive S50Run
  fun apply(env: Env) =>
    let u: S50U = S50D
    _P(env,
      "signature-override-specialization-with-guard-through-alias",
      S50D.g[U32](1).string() + " " + u.g[U32](1).string())

primitive S53Name
  fun apply[X](x: X): String =>
    iftype X <: U64 then "u64" else "other" end
trait S53T0
  fun get(): (U64 | None) => None
  fun label(): String => S53Name(get())
trait S53S is S53T0
  fun get(): U64 => 1
  fun mk(): S53S val => object val is S53S end
class val S53C is S53S
  new val create() => None
primitive S53Run
  fun apply(env: Env) =>
    _P(env,
      "signature-subtrait-literal-in-subtrait-label-typed-by-base-trait",
      S53C.label() + "|" + S53C.mk().label() + "|" + S53C.mk().mk().label())

trait S54U
  fun g[A: Any val](a: A): U8 => 0
  fun g[A: Any val](a: A): U8 iftype A <: U32 val => 1

trait S54V is S54U
  fun g[A: Any val](a: A): U8 iftype A <: U32 val => 7

class S54E is S54V
  new create() => None

primitive S54Run
  fun apply(env: Env) =>
    let v: S54V = S54E
    _P(env,
      "signature-subtrait-overriding-guarded-specialization-keeps-plain-body",
      S54E.g[U32](1).string() + " " + v.g[U32](1).string() + " " +
      S54E.g[U8](1).string())

trait S55U
  fun g[A: Any val](a: A): U8 => 0
  fun g[A: Any val](a: A): U8 iftype A <: U32 val => 1

trait S55V is S55U
  fun g[A: Any val](a: A): U8 => 5

class S55E is S55V
  new create() => None

primitive S55Run
  fun apply(env: Env) =>
    let v: S55V = S55E
    _P(env,
      "signature-subtrait-overriding-plain-specialization-keeps-guarded-body",
      S55E.g[U32](1).string() + " " + v.g[U32](1).string() + " " +
      S55E.g[U8](1).string())

trait S56Gen[A: Any val]
  fun label(x: U8 = 3): String => "gen" + x.string()
  fun grouped[T: Any val](): String => "gen"
  fun grouped[T: Any val](): String iftype T <: U8 => "gen8"

trait S56Sub is (S56Gen[U8] & S56Gen[String])

class S56Resolved is S56Sub
  new create() => None
  fun label(x: U8 = 4): String => "class" + x.string()
  fun grouped[T: Any val](): String => "class"
  fun grouped[T: Any val](): String iftype T <: U8 => "class8"

trait S56Middle is S56Sub
  fun label(x: U8 = 5): String => "middle" + x.string()
  fun grouped[T: Any val](): String => "middle"
  fun grouped[T: Any val](): String iftype T <: U8 => "middle8"

primitive S56TakesMiddle is S56Middle

// S56Pair[U8, U8] gives both S56Labels traits the same type argument, but the
// object literal still has to define label.
trait S56Pair[A: Any val, B: Any val] is (S56Labels[A] & S56Labels[B])
trait S56Labels[A: Any val]
  fun label(x: U8 = 3): String => "labels" + x.string()

primitive S56Run
  fun apply(env: Env) =>
    let c = S56Resolved
    let sub: S56Sub = c
    let gen_u8: S56Gen[U8] = c
    let gen_string: S56Gen[String] = c
    _P(env,
      "signature-subtrait-provided-with-differing-arguments-defined-by-class",
      c.label() + " " + sub.label() + " " + gen_u8.label() + " " +
      gen_string.label())
    _P(env,
      "signature-subtrait-provided-with-differing-arguments-defined-by-class",
      sub.grouped[U8]() + " " + sub.grouped[U16]())
    _P(env,
      "signature-subtrait-provided-with-differing-arguments-defined-by-class",
      S56TakesMiddle.label() + " " + S56TakesMiddle.grouped[U8]())

    let pair =
      object is S56Pair[U8, U8]
        fun label(x: U8 = 6): String => "object" + x.string()
      end
    _P(env,
      "signature-subtrait-provided-with-differing-arguments-defined-by-class",
      pair.label())

trait S57T[A: Any val]
  fun d(): String => "plain"
  fun d(): String iftype A <: U8 val => "u8"

trait S57S is S57T[U8]
  fun d(): String => "s-plain"

class S57C is S57S
  new create() => None

primitive S57Run
  fun apply(env: Env) => _P(env,
    "signature-subtrait-unguarded-method-overrides-true-trait-specialization",
    S57C.d())

trait S58T0[X: Stringable val]
  fun f(x: X): String => "t0 " + x.string()

trait S58S1 is S58T0[U8]

class S58C is S58S1
  new create() => None

primitive S58Run
  fun apply(env: Env) =>
    let s: S58S1 = S58C
    _P(env,
      "signature-subtrait-used-as-type-calls-provided-method",
      s.f(3))
