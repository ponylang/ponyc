class N032Bar[A: Any val]
  new create() => None
  fun f(x: A): U8 =>
    iftype A <: U8 then x else U8(7) end
primitive N032Run
  fun apply(env: Env) => _P(env,
    "narrowing-generic-class-dead-branch-returns-narrowed-param",
    N032Bar[String].f("s").string())

primitive N033P
class N033G[A: Any val]
  new create() => None
  fun f(x: A): String =>
    let v = iftype A <: Stringable val then x else "s" end
    let w: Stringable val = v
    w.string()
primitive N033Run
  fun apply(env: Env) => _P(env,
    "narrowing-generic-class-iftype-join-assigned-to-constraint",
    N033G[N033P].f(N033P))

class N034G[A]
  new create() => None
  fun f(): String =>
    let x = iftype A <: U8 then U32(2) else 1 end
    x.string()
primitive N034Run
  fun apply(env: Env) => _P(env,
    "narrowing-generic-class-literal-typed-by-dead-branch",
    N034G[String].f())

class N035G[A]
  new create() => None
  fun f(): String =>
    let x = iftype A <: U8 then U32(2) else 1 end
    (x - 2).string()
primitive N035Run
  fun apply(env: Env) => _P(env,
    "narrowing-generic-class-literal-typed-by-dead-branch-wraps",
    N035G[String].f())

class N036G[A: Any val]
  fun depth(): USize =>
    iftype A <: U8 then
      N036G[Array[A] val].depth() + 1
    else
      0
    end

primitive N036Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-generic-class-recurses-at-nested-type-under-iftype",
      N036G[U8].depth().string())

primitive N037P
class N037G[A: Any val]
  let _a: A
  new create(a: A) => _a = a
  fun mk(): A => _a
  fun f(): String =>
    iftype A <: Stringable val then
      let xs = [mk(); mk()]
      var s = String
      for x in xs.values() do s.append(x.string()) end
      s.clone()
    else "other" end
primitive N037Run
  fun apply(env: Env) => _P(env,
    "narrowing-generic-class-untaken-iftype-array-literal-control",
    N037G[N037P](N037P).f())

primitive N038P
class N038G[A: Any val]
  let _a: A
  new create(a: A) => _a = a
  fun mk(): A => _a
  fun f(b: Bool): String =>
    iftype A <: Stringable val then
      let x = if b then mk() else mk() end
      x.string()
    else "other" end
primitive N038Run
  fun apply(env: Env) => _P(env,
    "narrowing-generic-class-untaken-iftype-if-expression-control",
    N038G[N038P](N038P).f(true))

primitive N039P
primitive N039Show
  fun apply[S: Stringable val](s: S): String => s.string()
class N039G[A: Any val]
  let _a: A
  new create(a: A) => _a = a
  fun mk(): A => _a
  fun f(): String => iftype A <: Stringable val then N039Show(mk()) else "other" end
primitive N039Run
  fun apply(env: Env) => _P(env,
    "narrowing-generic-class-untaken-iftype-inferred-call-control",
    N039G[(N039P | None)](N039P).f())

primitive N136P
trait N136Foo[A: Any val]
  fun mk(): A
  fun f(): String => iftype A <: Stringable val then mk().string() else "other" end
primitive N136Run
  fun apply(env: Env) =>
    let o = object is N136Foo[(N136P | None)] fun mk(): N136P => N136P end
    _P(env,
      "narrowing-object-literal-iftype-false-for-non-stringable-union",
      o.f())

trait N137T2[A: Any val]
  fun q(): String =>
    iftype A <: U8 then (object val fun s(): String => "u8" end).s() else "o" end
trait N137T
  fun m(): N137T2[String] val => object val is N137T2[String] end
class N137C is N137T
  new create() => None
primitive N137Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-object-literal-in-dead-branch-of-trait-literal",
      N137C.m().q())

trait N138Named
  fun name(): String
trait N138Foo[A: Any val]
  fun f(): String =>
    let o = iftype A <: U8 then
      object is N138Named fun name(): String => "anon" end
    else
      return "early"
    end
    o.name()
class N138Bar is N138Foo[String]
  new create() => None
primitive N138Run
  fun apply(env: Env) => _P(env,
    "narrowing-object-literal-in-dead-iftype-branch",
    N138Bar.f())

trait N139Named
  fun name(): String
trait N139Foo[A: Any val]
  fun f(): String =>
    let o = iftype A <: U8 then
      object is N139Named
        fun name(): String => "anon"
        fun extra(): String => "extra"
      end
    else
      return "early"
    end
    o.name() + o.extra()
class N139Bar is N139Foo[String]
  new create() => None
primitive N139Run
  fun apply(env: Env) => _P(env,
    "narrowing-object-literal-in-dead-iftype-branch-extra-method",
    N139Bar.f())

trait N140Tr[X: Any val]
  fun g(x: X): String =>
    iftype X <: Stringable val then
      x.string()
    else "no" end

primitive N140P
  fun make[Y: Any val](): N140Tr[Y] val => object is N140Tr[Y] end

primitive N140Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-object-literal-of-method-type-parameter-keeps-iftype",
      N140P.make[U32]().g(9))
    _P(env,
      "narrowing-object-literal-of-method-type-parameter-keeps-iftype",
      N140P.make[None]().g(None))

trait N141Foo[A: Any val]
  fun mk(): A
  fun f(): String =>
    iftype A <: Stringable val then mk().string() else "other" end
class N141Q[B2: Any val]
  fun make(): N141Foo[(B2 | None)] =>
    object ref is N141Foo[(B2 | None)] fun mk(): None => None end
primitive N141Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-object-literal-override-result-in-iftype-branch-ref",
      N141Q[U8].make().f())
    _P(env,
      "narrowing-object-literal-override-result-in-iftype-branch-ref",
      N141Q[Array[U8] val].make().f())

trait N142Foo[A: Any val]
  fun mk(): A
  fun f(): String =>
    iftype A <: Stringable val then mk().string() else "other" end
class N142Q[B2: Any val]
  fun make(): N142Foo[(B2 | None)] val =>
    object is N142Foo[(B2 | None)] fun mk(): None => None end
primitive N142Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-object-literal-override-result-in-iftype-branch-val",
      N142Q[U8].make().f())
    _P(env,
      "narrowing-object-literal-override-result-in-iftype-branch-val",
      N142Q[Array[U8] val].make().f())

trait N143Foo[A: Any val]
  fun f(): String =>
    let o = iftype A <: U8 then
      object
        let v: U8 = 3
        fun name(): String => "anon"
      end
    else
      return "early"
    end
    o.v.string() + o.name()
class N143Bar is N143Foo[String]
  new create() => None
primitive N143Run
  fun apply(env: Env) => _P(env,
    "narrowing-object-literal-with-field-in-dead-iftype-branch",
    N143Bar.f())

trait N147T[A: Stringable val]
  fun f[Z: Any val](z: Z): {(): String} val =>
    let tag' = iftype A <: U8 then "u8 " else "" end
    iftype Z <: Array[A] val then
      {()(z): String =>
        try tag' + "first " + z(0)?.string() else "empty" end} val
    else
      {(): String => "no"} val
    end
class N147C1 is N147T[U8]
class N147C2 is N147T[String]
primitive N147Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-trait-lambda-captures-value-from-class-iftype",
      N147C1.f[Array[U8] val]([as U8: 3])())
    _P(env,
      "narrowing-trait-lambda-captures-value-from-class-iftype",
      N147C2.f[Array[String] val](["t"])())

trait N148T[A: Any val]
  fun get(): (U64 | None) => None
  fun m(): {(): USize} val =>
    let a: Array[U64] val = [1; 2]
    let b = get()
    {()(b): USize => iftype A <: U8 then match b | let u: U64 => u.usize() else 0 end else 0 end} val
class N148C is N148T[U8]
  new create() => None
  fun get(): U64 => 5
primitive N148Run
  fun apply(env: Env) => _P(env,
    "narrowing-trait-lambda-iftype-and-match-on-captured-value",
    N148C.m()().string())

trait N149Foo[A: Any val]
  fun f(v: A): String =>
    let g = {()(v): String => iftype A <: Stringable val then v.string() else "other" end} val
    g()
class N149Baz is N149Foo[Array[U8] val]
  new create() => None
primitive N149Run
  fun apply(env: Env) => _P(env,
    "narrowing-trait-lambda-iftype-false-for-class-type-argument",
    N149Baz.f([as U8: 1]))

trait N150Foo[A: Any val]
  fun mk(): A
  fun f(): String =>
    let v = mk()
    let g = {()(v): String => iftype A <: Stringable val then v.string() else "other" end} val
    g()
class N150Bar is N150Foo[U64]
  new create() => None
  fun mk(): U64 => 3
class N150Baz is N150Foo[(U64 | None)]
  new create() => None
  fun mk(): U64 => 4
primitive N150Run
  fun apply(env: Env) => _P(env,
    "narrowing-trait-lambda-iftype-with-capture-typed-per-class",
    N150Bar.f() + N150Baz.f())

trait N151T[A: Any val]
  fun get(): (U64 | None) => None
  fun m(): {ref(): USize} ref =>
    let a = [get()]
    {ref()(a): USize => iftype A <: U8 then a.size() else 0 end} ref
class N151C is N151T[U8]
  new create() => None
  fun get(): U64 => 1
primitive N151Run
  fun apply(env: Env) => _P(env,
    "narrowing-trait-lambda-iftype-with-captured-array",
    N151C.m()().string())

trait N152Foo[In: Any val]
  fun describe(x: In): {(): String} val =>
    iftype In <: String then {()(x): String => x.size().string()} val else {(): String => "other"} val end
class N152B is N152Foo[U8]
  new create() => None
primitive N152Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-trait-lambda-in-branch-that-cannot-run-checked-in-trait",
      N152B.describe(3)())

trait N153T[A: Stringable val]
  fun f[Z: Any val](z: Z): {(): String} val =>
    iftype Z <: Array[A] val then
      {()(z): String =>
        try "first " + z(0)?.string() else "empty" end} val
    else
      {(): String => "no"} val
    end

class N153C1 is N153T[U8]
class N153C2 is N153T[String]
class N153C3 is N153T[U8]

primitive N153Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-trait-lambda-in-iftype-branch-per-class-type-argument",
      N153C1.f[Array[U8] val]([as U8: 3])())
    _P(env,
      "narrowing-trait-lambda-in-iftype-branch-per-class-type-argument",
      N153C1.f[String]("s")())
    _P(env,
      "narrowing-trait-lambda-in-iftype-branch-per-class-type-argument",
      N153C2.f[Array[String] val](["t"])())
    _P(env,
      "narrowing-trait-lambda-in-iftype-branch-per-class-type-argument",
      N153C3.f[Array[U8] val]([as U8: 9])())

primitive N154P
trait N154Foo[A: Any val]
  fun mk(): A
  fun f(): String =>
    let g = {(a: A): String =>
      iftype A <: Stringable val then a.string() else "other" end}
    g(mk())
class N154Baz is N154Foo[(N154P | None)]
  new create() => None
  fun mk(): N154P => N154P
primitive N154Run
  fun apply(env: Env) => _P(env,
    "narrowing-trait-lambda-parameter-iftype-false-for-union",
    N154Baz.f())

trait N155Foo[A: Any val]
  fun mk(): A
  fun f(): String =>
    iftype A <: Stringable val then
      let v: A = mk()
      let o = object val fun g(): Stringable => v end
      "narrowed"
    else "other" end
class N155Q[B2: Any val] is N155Foo[B2]
  let _b: B2
  new create(b: B2) => _b = b
  fun mk(): B2 => _b
primitive N155Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-trait-literal-in-iftype-branch-captures-value-plain-arg",
      N155Q[U8](7).f())
    _P(env,
      "narrowing-trait-literal-in-iftype-branch-captures-value-plain-arg",
      N155Q[Array[U8] val]([as U8: 1]).f())

trait N156Foo[A: Any val]
  fun mk(): A
  fun f(): String =>
    iftype A <: Stringable val then
      let v: A = mk()
      let o = object val fun g(): Stringable => v end
      "narrowed"
    else "other" end
class N156Q[B2: Any val] is N156Foo[(B2 | None)]
  let _b: B2
  new create(b: B2) => _b = b
  fun mk(): B2 => _b
primitive N156Run
  fun apply(env: Env) =>
    _P(env,
      "narrowing-trait-literal-in-iftype-branch-captures-value-union-arg",
      N156Q[U8](7).f())
    _P(env,
      "narrowing-trait-literal-in-iftype-branch-captures-value-union-arg",
      N156Q[Array[U8] val]([as U8: 1]).f())
