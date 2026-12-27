interface O01N
  fun n(): String
class val O01K[A: Any val]
  new val create() => None
  fun m(): O01N val =>
    let f = {(): USize => Array[A].size() + 1}
    object val is O01N
      fun n(): String => f().string()
    end
primitive O01Run
  fun apply(env: Env) => _P(env,
    "object-literal-captures-lambda-in-generic-class",
    O01K[U8].m().n())

// Do not reorder: O02D must remain declared before O02T.
class O02D
  fun f(): String => (object val is O02T end).q("a")
trait O02T
  fun q(s: String): String => s
primitive O02Run
  fun apply(env: Env) => _P(env,
    "object-literal-in-class-method-declared-before-its-trait",
    O02D.f())

trait O03T
  fun name(): String => "T"
  fun val m(): O03T val
primitive O03C is O03T
  fun name(): String => "C"
  fun val m(): O03T val =>
    let me = this
    object val is O03T
      fun name(): String => "inner of " + me.name()
      fun val m(): O03T val => this
    end
primitive O03Run
  fun apply(env: Env) => _P(env,
    "object-literal-in-class-method-returns-itself",
    O03C.m().name()); _P(env,
    "object-literal-in-class-method-returns-itself",
    O03C.m().m().name())

primitive O04P
  fun m[B: Stringable val](b: B): Stringable val =>
    object val is Stringable
      fun string(): String iso^ => recover String .> append(b.string()) end
    end
primitive O04Run
  fun apply(env: Env) =>
    _P(env,
      "object-literal-in-generic-method-captures-type-param-value",
      O04P.m[U8](7).string())

trait O05Foo
  fun mk(): (U8 | None)
  fun f(): String =>
    let a = [mk()]
    a.push(None)
    var s = String
    for e in a.values() do
      s.append(match e | let u: U8 => u.string() | None => "none" end)
      s.append(",")
    end
    s.clone()
primitive O05Run
  fun apply(env: Env) =>
    let o = object is O05Foo fun mk(): U8 => 3 end
    _P(env,
      "object-literal-inherited-array-typed-by-trait-result-loop",
      o.f())

trait O06Foo
  fun mk(): (U8 | None)
  fun f(): USize =>
    let a = [mk()]
    a.push(None)
    a.size()
primitive O06Run
  fun apply(env: Env) =>
    let o = object is O06Foo fun mk(): U8 => 3 end
    _P(env,
      "object-literal-inherited-array-typed-by-trait-result-push",
      o.f().string())

primitive O07Name
  fun apply[X](x: X): String =>
    iftype X <: U64 then "u64" else "other" end
trait O07T0
  fun get(): (U64 | None)
  fun label(): String => O07Name(get())
trait O07S1 is O07T0
  fun get(): U64
trait O07S2 is O07T0
primitive O07Run
  fun apply(env: Env) =>
    let o = object val is (O07S2 & O07S1) fun get(): U64 => 1 end
    _P(env,
      "object-literal-inherited-body-typed-by-t0-not-s1",
      o.label())

primitive O08Name
  fun apply[X](x: X): String =>
    iftype X <: U64 then "u64" else "other" end
trait O08T
  fun get(): (U64 | None) => None
  fun label(): String =>
    let v =
      match get()
      | let n: U64 => "u64 " + n.string()
      | None => "none"
      end
    O08Name(get()) + " " + v
primitive O08Run
  fun apply(env: Env) =>
    let o = object val is O08T fun get(): U64 => 7 end
    _P(env,
      "object-literal-inherited-body-uses-trait-result-type",
      o.label())

trait O09T
  fun f(x: U64 = 1): U64 => x
  fun g(): U64 => f()
primitive O09Run
  fun apply(env: Env) =>
    let o = object val is O09T fun f(x: U64 = 2): U64 => x end
    _P(env,
      "object-literal-inherited-call-uses-its-own-default-argument",
      o.g().string())

trait O10Foo
  fun mk(): (U8 | String)
  fun f(c: Bool): String =>
    let x = if c then mk() else 1 end
    x.string()
primitive O10Run
  fun apply(env: Env) =>
    let o = object is O10Foo fun mk(): String => "s" end
    _P(env,
      "object-literal-inherited-if-literal-typed-by-trait-result",
      o.f(false))
    _P(env,
      "object-literal-inherited-if-literal-typed-by-trait-result",
      o.f(true))

primitive O11Sink
  fun apply(s: String val): USize => s.size()
trait O11Foo
  fun name(): String val
  fun f(): USize =>
    let s = name()
    O11Sink(s) + O11Sink(s)
primitive O11Run
  fun apply(env: Env) =>
    let o = object is O11Foo fun name(): String iso^ => "ab".clone() end
    _P(env,
      "object-literal-inherited-local-typed-by-trait-result-val",
      o.f().string())

trait O12Foo[A: Any val]
  fun mk(): (A | U8)
  fun f(): String =>
    match mk()
    | let u: U8 => "u"
    | let a: A => "a"
    end
primitive O12Run
  fun apply(env: Env) =>
    let o = object is O12Foo[U8] fun mk(): U8 => U8(1) end
    _P(env,
      "object-literal-inherited-match-on-collapsed-union-plain-u8",
      o.f())

trait O13Foo[A: Any val]
  fun mk(): (A | U8)
  fun f(): String =>
    match mk()
    | let u: U8 => "u"
    | let a: A => "a"
    end
primitive O13Run
  fun apply(env: Env) =>
    let o = object is O13Foo[U8] fun mk(): (U8 | U8) => U8(1) end
    _P(env,
      "object-literal-inherited-match-on-collapsed-union-repeated-u8",
      o.f())

trait O14Foo
  fun mk(): U8 ?
  fun f(): U8 => try mk()? else 0 end
primitive O14Run
  fun apply(env: Env) =>
    let o = object is O14Foo fun mk(): U8 => 3 end
    _P(env,
      "object-literal-inherited-try-around-nonpartial-override",
      o.f().string())

class O15Cell[A: Any val]
  var v: A
  new create(v': A) => v = v'
  fun ref set(v': A) => v = v'
trait O15Foo
  fun mk(): (U8 | None)
  fun f(): String =>
    let c = O15Cell(mk())
    c.set(None)
    "ok"
primitive O15Run
  fun apply(env: Env) =>
    let o = object is O15Foo fun mk(): U8 => 3 end
    _P(env,
      "object-literal-inherited-type-argument-inferred-from-trait-result",
      o.f())

trait O16Foo
  fun mk(): (U8 | None)
  fun f(): String =>
    var v = mk()
    v = None
    "ok"
primitive O16Run
  fun apply(env: Env) =>
    let o = object is O16Foo fun mk(): U8 => 3 end
    _P(env,
      "object-literal-inherited-var-typed-by-trait-result-assign",
      o.f())

trait O17Foo
  fun mk(): (U8 | None)
  fun f(): String =>
    var v = mk()
    let s1 = match v | let u: U8 => u.string() | None => "none" end
    v = None
    let s2 = match v | let u: U8 => u.string() | None => "none" end
    s1 + "/" + s2
primitive O17Run
  fun apply(env: Env) =>
    let o = object is O17Foo fun mk(): U8 => 3 end
    _P(env,
      "object-literal-inherited-var-typed-by-trait-result-match",
      o.f())

// Do not reorder: O18Make must remain declared before O18Defines and
// O18Marker.
primitive O18Make
  fun apply(): O18Defines val =>
    object is (O18Defines & O18Marker) end

primitive O18Run
  fun apply(env: Env) =>
    _P(env,
      "object-literal-inherits-default-from-trait-declared-after-use",
      O18Make().show(6))

trait O18Defines
  fun show(t: U8): String => "<" + t.string() + ">"

trait O18Marker

trait O19Tr[X: Stringable val]
  fun g(x: X): String =>
    let y: X = x
    y.string()

primitive O19P
  fun make(): O19Tr[U8] val => object val is O19Tr[U8] end

primitive O19Run
  fun apply(env: Env) =>
    _P(env,
      "object-literal-inherits-default-with-type-param-local",
      O19P.make().g(7))

primitive O20Run
  fun apply(env: Env) =>
    _P(env,
      "object-literal-inherits-default-with-type-param-local-generic",
      O20P.make[U32]().g(5).string())

trait O20Tr[X: Stringable val]
  fun g(x: X): X =>
    let y: X = x
    y

primitive O20P
  fun make[Y: Stringable val](): O20Tr[Y] val => object val is O20Tr[Y] end

interface _O21Closure
  fun apply(x: U64): U64

primitive O21Run
  fun apply(env: Env) =>
    let f = {(x: U64): U64 => x + 1}
    let g: _O21Closure val = f
    _P(env,
      "object-literal-lambda-assigned-to-private-interface-local",
      g(1).string())

primitive O22Run
  fun apply(env: Env) =>
    let f = {(x: U8) => x + 1}
    let o = object
      fun g(): U8 => 3
    end
    _P(env,
      "object-literal-lambda-returns-none-beside-object-literal",
      f(3).string() + o.g().string())

primitive O23Run
  fun apply(env: Env) =>
    let f = {(x: U8) => x + 1}
    _P(env,
      "object-literal-lambda-without-result-type-prints-none",
      f(1).string())

primitive O24Name
  fun apply[X](x: X): String =>
    iftype X <: U64 then "u64" else "other" end
trait O24U
  fun n(): String => "u"
trait O24T
  fun get(): (U64 | None) => None
  fun m(): O24U val =>
    let v = get()
    object val is O24U fun n(): String => O24Name(v) end
primitive O24Run
  fun apply(env: Env) =>
    let o = object val is O24T fun get(): U64 => 1 end
    _P(env,
      "object-literal-nested-literal-captures-trait-typed-value",
      o.m().n())

primitive O25Name
  fun apply[X](x: X): String =>
    iftype X <: U64 then "u64" else "other" end
trait O25U[B: Any val]
  fun n(): String => "u"
trait O25T[A: Any val]
  fun get(): (U64 | None) => None
  fun m(): O25U[Array[A] val] val =>
    let v = get()
    object val is O25U[Array[A] val] fun n(): String => O25Name(v) end
primitive O25Run
  fun apply(env: Env) =>
    let o = object val is O25T[U8] fun get(): U64 => 1 end
    _P(env,
      "object-literal-nested-literal-captures-trait-typed-value-generic",
      o.m().n())

trait O26T[A: Any val]
  fun n(): String => "n"
  fun wrap(): O26T[Array[A] val] val => object val is O26T[Array[A] val] end
class val O26Leaf is O26T[U8]
  new val create() => None
  fun wrap(): O26T[Array[U8] val] val =>
    object val is O26T[Array[U8] val] fun n(): String => "wrapped leaf" end
primitive O26Run
  fun apply(env: Env) =>
    let t: O26T[String] val =
      object val is O26T[String] fun n(): String => "custom" end
    _P(env,
      "object-literal-overrides-default-of-recursive-trait",
      t.n())
    _P(env,
      "object-literal-overrides-default-of-recursive-trait",
      O26Leaf.wrap().n())

// Do not reorder: O27Make must remain declared before O27DM, O27Defines, and
// O27Marker.
primitive O27Make
  fun apply(): O27Defines val =>
    object is O27DM end

primitive O27Run
  fun apply(env: Env) =>
    _P(env,
      "object-literal-provides-alias-of-intersection",
      O27Make().show(6))

type O27DM is (O27Defines & O27Marker)

trait O27Defines
  fun show(t: U8): String => "<" + t.string() + ">"

trait O27Marker

primitive O28Run
  fun apply(env: Env) =>
    let f = {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => {(): U64 => U64(1)}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()
    _P(env,
      "object-literal-seventy-nested-lambdas",
      f.string())
