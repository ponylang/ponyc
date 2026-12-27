primitive N043P
trait N043Foo[A: Any val]
  fun mk(): A
  fun f(): String =>
    iftype A <: Stringable val then
      let s: Stringable val = mk()
      "s"
    else "other" end
// Do not reorder: N043Baz must remain declared after N043Run.
primitive N043Run
  fun apply(env: Env) =>
    let o = N043Baz
    _P(env,
      "narrowing-iftype-branch-cannot-run-assignment-class-after-main",
      o.f())
class N043Baz is N043Foo[(N043P | None)]
  new create() => None
  fun mk(): N043P => N043P

trait N044Foo[A: Any val]
  fun f(): String =>
    iftype A <: U8 val then let y: A = 3; y.string() else "o" end
class N044C is N044Foo[String]
  new create() => None
primitive N044Run
  fun apply(env: Env) => _P(env,
    "narrowing-iftype-branch-cannot-run-assigns-number-literal",
    N044C.f())

primitive N045P
trait N045Foo[A: Any val]
  fun mk(): A
  fun f(): String => iftype A <: Stringable val then mk().string() else "other" end
class N045Baz is N045Foo[(N045P | None)]
  new create() => None
  fun mk(): N045P => N045P
primitive N045Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-iftype-branch-cannot-run-calls-on-override-return",
      N045Baz.f())

trait N046Foo[A: Any val, B: Any val]
  fun f(x: A): String =>
    iftype A <: Array[B] val then x.size().string() else "else" end
class N046Q[B2: Any val] is N046Foo[U8, B2]
  new create() => None
primitive N046Run
  fun apply(env: Env) => _P(env,
    "narrowing-iftype-branch-cannot-run-for-generic-class-provider",
    N046Q[U8].f(3))

interface val N047Make
  new val create()

primitive N047P
  new create() => None
  new special() => None
  fun text(): String => "255"

primitive N047Q

trait N047Foo[A: N047Make]
  fun f(s: String = iftype A <: N047P then A.special().text() else "other" end): String => s
class N047Bar is N047Foo[N047Q]
  new create() => None
primitive N047Run
  fun apply(env: Env) => _P(env,
    "narrowing-iftype-branch-cannot-run-in-default-argument",
    N047Bar.f())

interface val N048Make
  new val create()

primitive N048P
  fun name(): String => "P"

primitive N048Q

trait N048Foo[A: N048Make]
  fun f(s: String = iftype A <: N048P then A.name() else "other" end): String => s

class N048Bar is N048Foo[N048Q]
  new create() => None

primitive N048Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-iftype-branch-cannot-run-in-default-argument-calls-missing-method",
      N048Bar.f())
    let t: N048Foo[N048Q] = N048Bar
    _P(env,
      "narrowing-iftype-branch-cannot-run-in-default-argument-calls-missing-method",
      t.f())

interface val N049Mk
  new val create()

interface val N049HasF
  new val create()
  fun f(): U8 ?

primitive N049P2

class N049G[A: N049Mk val]
  fun g(x: U8 = iftype A <: N049HasF then try A.f()? else 0 end else 1 end): U8 =>
    x

primitive N049Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-iftype-branch-cannot-run-in-generic-class-default-argument",
      N049G[N049P2].g().string())

primitive N050P
interface N050Foo[A: Any val]
  fun mk(): A
  fun f(): String =>
    iftype A <: Stringable val then mk().string() else "other" end
class N050Baz is N050Foo[(N050P | None)]
  new create() => None
  fun mk(): N050P => N050P
primitive N050Run
  fun apply(env: Env) => _P(env,
    "narrowing-iftype-branch-cannot-run-interface",
    N050Baz.f())

class N051Bar
  new create() => None
  fun ref mutate(): U8 => 1
trait N051T[A: Any #read]
  fun f(a: A): String =>
    iftype A <: N051Bar ref then a.mutate().string() else "other" end
class N051C is N051T[String val]
  new create() => None
primitive N051Run
  fun apply(env: Env) => _P(env,
    "narrowing-iftype-branch-cannot-run-method-missing-on-string",
    N051C.f("x"))

trait N052Foo[In: Any val]
  fun describe(x: In): String =>
    iftype In <: String then x.size().string() else "other" end
class N052Baz is N052Foo[U8]
primitive N052Run
  fun apply(env: Env) => _P(env,
    "narrowing-iftype-branch-cannot-run-method-missing-on-u8",
    N052Baz.describe(3))

primitive N053P
trait N053Foo[A: Any val]
  fun mk(): A
  fun f(): String =>
    let m = mk()
    iftype A <: Stringable val then m.string() else "other" end
class N053Baz is N053Foo[(N053P | None)]
  new create() => None
  fun mk(): N053P => N053P
primitive N053Run
  fun apply(env: Env) => _P(env,
    "narrowing-iftype-branch-cannot-run-on-local-bound-before",
    N053Baz.f())

trait N054Foo[A: Any val]
  fun mk(): A
  fun f(): String =>
    iftype A <: Stringable val then mk().string() else "other" end
class N054Baz is N054Foo[(Array[U8] val | None)]
  new create() => None
  fun mk(): Array[U8] val => [as U8: 1]
primitive N054Run
  fun apply(env: Env) => _P(env,
    "narrowing-iftype-branch-cannot-run-override-returns-array",
    N054Baz.f())

primitive N055P
class N055Box
  fun ref take(s: String iso): String val => consume s
trait N055Foo[A: Any val]
  fun mk(): A
  fun f(): String =>
    iftype A <: Stringable val then
      let b = N055Box
      b.take(mk().string().clone())
    else
      "other"
    end
class N055C is N055Foo[N055P]
  new create() => None
  fun mk(): N055P => N055P
primitive N055Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-iftype-branch-cannot-run-passes-consumed-iso",
      N055C.f())

trait N056Foo[In: Any val]
  fun f(x: In): String =>
    iftype In <: String then
      match x | let s: String => s end
    else "other" end
class N056Bar is N056Foo[U8]
primitive N056Run
  fun apply(env: Env) => _P(env,
    "narrowing-iftype-branch-cannot-run-with-incomplete-match",
    N056Bar.f(1))

trait N057Foo[A: Any val]
  fun mk(): A
  fun f(x: A): String =>
    iftype A <: Stringable val then
      let y: A = mk()
      let z: A = x
      y.string() + z.string()
    else "other" end
class N057Bar is N057Foo[Array[U8] val]
  fun mk(): Array[U8] val => [as U8: 1]
primitive N057Run
  fun apply(env: Env) => _P(env,
    "narrowing-iftype-branch-cannot-run-with-locals-of-type-parameter",
    N057Bar.f([as U8: 2]))

trait N058Foo[A: Any val]
  fun mk(): A
  fun f(): String =>
    iftype A <: Stringable val then mk().string() else "other" end
class N058Bar is N058Foo[U8]
  fun mk(): U8 => 3
class N058Baz is N058Foo[Array[U8] val]
  fun mk(): Array[U8] val => [as U8: 1]
primitive N058Run
  fun apply(env: Env) => _P(env,
    "narrowing-iftype-branch-runs-for-one-class-not-another",
    N058Bar.f()); _P(env,
    "narrowing-iftype-branch-runs-for-one-class-not-another",
    N058Baz.f())

trait val N059HasGet
  fun get(): (U64 | None)
class val N059Thing
  new val create() => None
  fun get(): U64 => 1
primitive N059Show
  fun apply[T: Any val](t: T): String =>
    iftype T <: U64 then "exact" else "wide" end
class N059Bar[A: Any val]
  new create() => None
  fun f(a: A): String =>
    let x = iftype A <: N059HasGet val then a.get() else U64(5) end
    N059Show(x)
primitive N059Run
  fun apply(env: Env) => _P(env,
    "narrowing-iftype-branch-uses-constraint-return-generic-class",
    N059Bar[N059Thing].f(N059Thing))

trait val N060HasGet
  fun get(): (U64 | None)
class val N060Thing
  new val create() => None
  fun get(): U64 => 1
primitive N060Show
  fun apply[T: Any val](t: T): String =>
    iftype T <: U64 then "exact" else "wide" end
trait N060Foo[A: Any val]
  fun f(a: A): String =>
    let x = iftype A <: N060HasGet val then a.get() else U64(5) end
    N060Show(x)
class N060Bar is N060Foo[N060Thing]
  new create() => None
primitive N060Run
  fun apply(env: Env) => _P(env,
    "narrowing-iftype-branch-uses-constraint-return-trait",
    N060Bar.f(N060Thing))
