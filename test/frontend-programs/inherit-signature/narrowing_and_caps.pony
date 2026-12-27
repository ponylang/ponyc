primitive S04Name
  fun apply[X](x: X): String =>
    iftype X <: U64 then "u64" else "other" end
trait S04T0
  fun get(): (U64 | None)
  fun label(): String => S04Name(get())
trait S04S1 is S04T0
  fun get(): U64
trait S04S2 is S04T0
trait S04M
  fun mk(): S04T0 val => object val is (S04T0 & S04S1) fun get(): U64 => 1 end
class val S04C is S04M
  new val create() => None
primitive S04Run
  fun apply(env: Env) =>
    _P(env,
      "signature-first-provider-base-before-subtrait-trait-literal",
      S04C.mk().label())

primitive S05Name
  fun apply[X](x: X): String =>
    iftype X <: U64 then "u64" else "other" end
trait S05T0
  fun get(): (U64 | None)
  fun label(): String => S05Name(get())
trait S05S1 is S05T0
  fun get(): U64
trait S05S2 is S05T0
class val S05K is (S05S1 & S05S2)
  new val create() => None
  fun get(): U64 => 1
primitive S05Run
  fun apply(env: Env) =>
    _P(env,
      "signature-first-provider-narrowing-subtrait-first-class",
      S05K.label())

primitive S06Name
  fun apply[X](x: X): String =>
    iftype X <: U64 then "u64" else "other" end
trait S06T0
  fun get(): (U64 | None)
  fun label(): String => S06Name(get())
trait S06S1 is S06T0
  fun get(): U64
trait S06S2 is S06T0
primitive S06Run
  fun apply(env: Env) =>
    let o = object val is (S06S1 & S06S2) fun get(): U64 => 1 end
    _P(env,
      "signature-first-provider-narrowing-subtrait-first-object-literal",
      o.label())

primitive S07Name
  fun apply[X](x: X): String =>
    iftype X <: U64 then "u64" else "other" end
trait S07T0
  fun get(): (U64 | None)
  fun label(): String => S07Name(get())
trait S07S1 is S07T0
  fun get(): U64
trait S07S2 is S07T0
trait S07M
  fun mk(): S07T0 val => object val is (S07S1 & S07S2) fun get(): U64 => 1 end
class val S07C is S07M
  new val create() => None
primitive S07Run
  fun apply(env: Env) =>
    _P(env,
      "signature-first-provider-narrowing-subtrait-first-trait-literal",
      S07C.mk().label())

primitive S08Name
  fun apply[X](x: X): String =>
    iftype X <: U64 then "u64" else "other" end
trait S08T0
  fun get(): (U64 | None)
  fun label(): String => S08Name(get())
trait S08S1 is S08T0
  fun get(): U64
trait S08S2 is S08T0
trait S08M
  fun mk(): S08T0 val => object val is (S08S2 & S08S1) fun get(): U64 => 1 end
class val S08C is S08M
  new val create() => None
primitive S08Run
  fun apply(env: Env) =>
    _P(env,
      "signature-first-provider-plain-subtrait-first-trait-literal",
      S08C.mk().label())

primitive S09Name
  fun apply[X](x: X): String =>
    iftype X <: U64 then "u64" else "other" end
trait S09T0
  fun get(): (U64 | None)
  fun label(): String => S09Name(get())
trait S09S1 is S09T0
  fun get(): U64
trait S09S2 is S09T0
trait S09M
  fun mk(): S09T0 val => object val is (S09S1 & S09T0) fun get(): U64 => 1 end
class val S09C is S09M
  new val create() => None
primitive S09Run
  fun apply(env: Env) =>
    _P(env,
      "signature-first-provider-subtrait-before-base-trait-literal",
      S09C.mk().label())

primitive S24Sink
  fun apply(s: String val): USize => s.size()
trait S24Foo
  fun name(): String val
  fun f(): USize =>
    let s: String val = name()
    S24Sink(s) + S24Sink(s)
primitive S24Run
  fun apply(env: Env) =>
    let o = S24O
    _P(env,
      "signature-iso-override-keeps-val-local-class",
      o.f().string())
class S24O is S24Foo
  new create() => None
  fun name(): String iso^ => "ab".clone()

primitive S25Sink
  fun apply(s: String val): USize => s.size()
trait S25Foo
  fun name(): String val
  fun f(): USize =>
    let s: String val = name()
    S25Sink(s) + S25Sink(s)
primitive S25Run
  fun apply(env: Env) =>
    let o = object is S25Foo fun name(): String iso^ => "ab".clone() end
    _P(env,
      "signature-iso-override-keeps-val-local-object-literal",
      o.f().string())

trait S37Foo
  fun mk(): (U8 | None)
  fun f(): String =>
    let a: Array[(U8 | None)] = [mk()]
    a.push(None)
    var s = String
    for e in a.values() do
      s.append(match e | let u: U8 => u.string() | None => "none" end)
      s.append(",")
    end
    s.clone()
primitive S37Run
  fun apply(env: Env) =>
    let o = object is S37Foo fun mk(): U8 => 3 end
    _P(env,
      "signature-narrower-override-array-literal-values-object-literal",
      o.f())

trait S38Foo
  fun mk(): (U8 | None)
  fun f(): USize =>
    let a: Array[(U8 | None)] = [mk()]
    a.push(None)
    a.size()
class S38C is S38Foo
  new create() => None
  fun mk(): U8 => 3
primitive S38Run
  fun apply(env: Env) => _P(env,
    "signature-narrower-override-keeps-array-literal-type-class",
    S38C.f().string())

trait S39Foo
  fun mk(): (U8 | None)
  fun f(): USize =>
    let a: Array[(U8 | None)] = [mk()]
    a.push(None)
    a.size()
primitive S39Run
  fun apply(env: Env) =>
    let o = object is S39Foo fun mk(): U8 => 3 end
    _P(env,
      "signature-narrower-override-keeps-array-literal-type-object-literal",
      o.f().string())

class S40Cell[A: Any val]
  var v: A
  new create(v': A) => v = v'
  fun ref set(v': A) => v = v'
trait S40Foo
  fun mk(): (U8 | None)
  fun f(): String =>
    let c = S40Cell[(U8 | None)](mk())
    c.set(None)
    "ok"
primitive S40Run
  fun apply(env: Env) =>
    let o = S40O
    _P(env,
      "signature-narrower-override-keeps-generic-argument-class",
      o.f())
class S40O is S40Foo
  new create() => None
  fun mk(): U8 => 3

class S41Cell[A: Any val]
  var v: A
  new create(v': A) => v = v'
  fun ref set(v': A) => v = v'
trait S41Foo
  fun mk(): (U8 | None)
  fun f(): String =>
    let c = S41Cell[(U8 | None)](mk())
    c.set(None)
    "ok"
primitive S41Run
  fun apply(env: Env) =>
    let o = object is S41Foo fun mk(): U8 => 3 end
    _P(env,
      "signature-narrower-override-keeps-generic-argument-object-literal",
      o.f())

trait S42Foo
  fun mk(): (U8 | String)
  fun f(c: Bool): String =>
    let x: (U8 | String) = if c then mk() else 1 end
    x.string()
class S42C is S42Foo
  new create() => None
  fun mk(): String => "s"
primitive S42Run
  fun apply(env: Env) => _P(env,
    "signature-narrower-override-keeps-union-local-in-if-class",
    S42C.f(false))

trait S43Foo
  fun mk(): (U8 | String)
  fun f(c: Bool): String =>
    let x: (U8 | String) = if c then mk() else 1 end
    x.string()
primitive S43Run
  fun apply(env: Env) =>
    let o = object is S43Foo fun mk(): String => "s" end
    _P(env,
      "signature-narrower-override-keeps-union-local-in-if-object-literal",
      o.f(false))
    _P(env,
      "signature-narrower-override-keeps-union-local-in-if-object-literal",
      o.f(true))

trait S44Foo
  fun mk(): (U8 | None)
  fun f(): String =>
    var v: (U8 | None) = mk()
    v = None
    "ok"
primitive S44Run
  fun apply(env: Env) =>
    let o = object is S44Foo fun mk(): U8 => 3 end
    _P(env,
      "signature-narrower-override-keeps-union-var-object-literal",
      o.f())

trait S45T
  fun get(): (U64 | None)
  fun f(): String =>
    var x: (U64 | None) = get()
    x = None
    "ok"
class S45C is S45T
  new create() => None
  fun get(): U64 => 1
primitive S45Run
  fun apply(env: Env) => _P(env,
    "signature-narrower-override-keeps-union-var-u64-class",
    S45C.f())

trait S46Foo
  fun mk(): (U8 | None)
  fun f(): String =>
    var v: (U8 | None) = mk()
    v = None
    "ok"
class S46C is S46Foo
  new create() => None
  fun mk(): U8 => 3
primitive S46Run
  fun apply(env: Env) => _P(env,
    "signature-narrower-override-keeps-union-var-u8-class",
    S46C.f())

trait S47Foo
  fun mk(): (U8 | None)
  fun f(): String =>
    var v: (U8 | None) = mk()
    let s1 = match v | let u: U8 => u.string() | None => "none" end
    v = None
    let s2 = match v | let u: U8 => u.string() | None => "none" end
    s1 + "/" + s2
primitive S47Run
  fun apply(env: Env) =>
    let o = object is S47Foo fun mk(): U8 => 3 end
    _P(env,
      "signature-narrower-override-union-var-match-object-literal",
      o.f())

primitive S48P
trait S48Foo
  fun mk(): (S48P | None)
  fun mk3(): (S48P | None)
  fun f(): String =>
    var v: (S48P | None) = mk()
    v = mk3()
    if v is None then "none" else "p" end
class S48C is S48Foo
  new create() => None
  fun mk(): S48P => S48P
  fun mk3(): None => None
primitive S48Run
  fun apply(env: Env) => _P(env,
    "signature-narrower-overrides-keep-union-var-two-methods-class",
    S48C.f())
