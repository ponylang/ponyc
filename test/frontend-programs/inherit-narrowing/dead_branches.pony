primitive N005P
trait N005Foo[A: Any val]
  fun mk(): A
  fun f(): String =>
    iftype A <: Stringable val then
      let xs = [mk(); mk()]
      var s = String
      for x in xs.values() do s.append(x.string()) end
      s.clone()
    else "other" end
class N005Baz is N005Foo[N005P]
  new create() => None
  fun mk(): N005P => N005P
primitive N005Run
  fun apply(env: Env) => _P(env,
    "narrowing-dead-branch-array-literal-of-narrowed-values",
    N005Baz.f())

primitive N006P
trait N006Foo[A: Any val]
  fun mk(): A
  fun f(b: Bool): String =>
    iftype A <: Stringable val then
      let x = if b then mk() else mk() end
      x.string()
    else "other" end
class N006Baz is N006Foo[N006P]
  new create() => None
  fun mk(): N006P => N006P
primitive N006Run
  fun apply(env: Env) => _P(env,
    "narrowing-dead-branch-if-joining-narrowed-values",
    N006Baz.f(true))

primitive N007P
primitive N007Show
  fun apply[S: Stringable val](s: S): String => s.string()
trait N007Foo[A: Any val]
  fun mk(): A
  fun f(): String => iftype A <: Stringable val then N007Show(mk()) else "other" end
class N007Baz is N007Foo[N007P]
  new create() => None
  fun mk(): N007P => N007P
primitive N007Run
  fun apply(env: Env) => _P(env,
    "narrowing-dead-branch-infers-type-argument",
    N007Baz.f())

primitive N008P
primitive N008Show
  fun apply[S: Stringable val](s: S): String => s.string()
trait N008Foo[A: Any val]
  fun mk(): A
  fun f(): String => iftype A <: Stringable val then N008Show(mk()) else "other" end
class N008Baz is N008Foo[(N008P | None)]
  new create() => None
  fun mk(): N008P => N008P
primitive N008Run
  fun apply(env: Env) => _P(env,
    "narrowing-dead-branch-infers-type-argument-union-type-argument",
    N008Baz.f())

primitive N009P
trait N009Foo[A: Any val]
  fun mk(): A
  fun f(): String =>
    iftype A <: Stringable val then
      let x = mk()
      x.string()
    else "other" end
class N009Baz is N009Foo[N009P]
  new create() => None
  fun mk(): N009P => N009P
primitive N009Run
  fun apply(env: Env) => _P(env,
    "narrowing-dead-branch-let-inferred-from-narrowed-value",
    N009Baz.f())

interface N010Sizer
  fun apply(): USize
trait N010T[A: Any val]
  fun get(): (U64 | None) => None
  fun m(): N010Sizer ref =>
    let a = [get()]
    iftype A <: String then
      object ref
        fun apply(): USize => a.size()
      end
    else
      object ref fun apply(): USize => 7 end
    end
class N010C is N010T[U8]
  new create() => None
  fun get(): U64 => 1
primitive N010Run
  fun apply(env: Env) => _P(env,
    "narrowing-dead-branch-literal-captures-local",
    N010C.m()().string())

trait N011Foo[A: Any val]
  fun mk(): (A | None)
  fun f(): String =>
    let x = iftype A <: U8 then mk() else None end
    match x | None => "none" else "some" end
class N011Bar is N011Foo[String]
  new create() => None
  fun mk(): String => "s"
primitive N011Run
  fun apply(env: Env) => _P(env,
    "narrowing-dead-branch-overridden-return-joins-result",
    N011Bar.f())

primitive N012P
primitive N012Show
  fun apply[T: Stringable val](t: T): String => t.string()
trait N012Foo[A: Any val]
  fun f(x: A): String =>
    let v = iftype A <: Stringable val then N012Show(x) else "s" end
    v
class N012C is N012Foo[N012P]
  new create() => None
primitive N012Run
  fun apply(env: Env) => _P(env,
    "narrowing-dead-branch-result-bound-to-inferred-local",
    N012C.f(N012P))

primitive N013Show
  fun apply[T: Any val](t: T): String =>
    iftype T <: String then "exact" else "wide" end
trait N013Foo[A: Any val]
  fun f(x: A): String =>
    let r = iftype A <: String then match x | let s: String => s end else "e" end
    N013Show(r)
class N013Bar is N013Foo[(String | U8)]
  new create() => None
primitive N013Run
  fun apply(env: Env) => _P(env,
    "narrowing-dead-branch-result-typed-as-in-generic-class",
    N013Bar.f(U8(1)))

trait N014Foo[A: Any val]
  fun f(x: A): U8 =>
    let y: U8 = iftype A <: U8 then x else U8(7) end
    y + 1
class N014Bar is N014Foo[String]
  new create() => None
primitive N014Run
  fun apply(env: Env) => _P(env,
    "narrowing-dead-branch-value-assigned-to-typed-local",
    N014Bar.f("s").string())

primitive N015P
trait N015Foo[A: Any val]
  fun mk(): A
  fun f(): String =>
    iftype A <: Stringable val then
      let s: Stringable val = mk()
      "s"
    else "other" end
primitive N015Run
  fun apply(env: Env) =>
    let o = object is N015Foo[(N015P | None)] fun mk(): N015P => N015P end
    _P(env,
      "narrowing-dead-iftype-branch-for-object-literal-provider",
      o.f())

class N016G[A: Any val]
  fun take(a: A): String => "took"
  fun f(x: A): String =>
    iftype A <: Stringable val then take(x) else "other" end
primitive N016Run
  fun apply(env: Env) => _P(env,
    "narrowing-dead-iftype-branch-passes-narrowed-arg-generic-class",
    N016G[Array[U8] val].f([as U8: 1]))

trait N017Foo[A: Any val]
  fun take(a: A): String => "took"
  fun f(x: A): String =>
    iftype A <: Stringable val then take(x) else "other" end
class N017Baz is N017Foo[Array[U8] val]
  new create() => None
primitive N017Run
  fun apply(env: Env) => _P(env,
    "narrowing-dead-iftype-branch-passes-narrowed-arg-to-inherited",
    N017Baz.f([as U8: 1]))

primitive N018Sink
  fun apply(a: Array[U8] val): String => "sunk"
trait N018Foo[A: Any val]
  fun f(x: A, g: {(A): String} val): String =>
    iftype A <: Stringable val then g(x) else "other" end
class N018Baz is N018Foo[Array[U8] val]
  new create() => None
primitive N018Run
  fun apply(env: Env) => _P(env,
    "narrowing-dead-iftype-branch-passes-narrowed-arg-to-lambda",
    N018Baz.f([as U8: 1], {(a: Array[U8] val): String => "g"}))

trait N019Foo[A: Any val]
  fun take(a: A): String
  fun f(x: A): String =>
    iftype A <: Stringable val then take(x) else "other" end
class N019Baz is N019Foo[Array[U8] val]
  new create() => None
  fun take(a: Array[U8] val): String => "took"
primitive N019Run
  fun apply(env: Env) => _P(env,
    "narrowing-dead-iftype-branch-passes-narrowed-arg-to-override",
    N019Baz.f([as U8: 1]))

class N020Bar
  var n: U8 = 0
  new create() => None
  fun ref mutate(): U8 => n = n + 1; n
primitive N020G[A: N020Bar #read]
  fun f(a: A): String =>
    iftype A <: N020Bar ref then a.mutate().string() else "other" end
primitive N020Run
  fun apply(env: Env) => _P(env,
    "narrowing-dead-iftype-ref-branch-calls-ref-method-generic",
    N020G[N020Bar val].f(recover val N020Bar end))

class N021Bar

  fun ref mutate(): U8 => 1
primitive N021G[A: Any #read]
  fun f(a: A): String =>
    iftype A <: N021Bar ref then a.mutate().string() else "other" end


primitive N021Run
  fun apply(env: Env) => _P(env,
    "narrowing-dead-iftype-ref-branch-unrelated-type-arg-generic",
    N021G[String val].f("x"))
