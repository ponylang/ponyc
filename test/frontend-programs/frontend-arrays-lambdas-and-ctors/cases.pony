actor AL01Out is OutStream
  let _collector: _Collector
  let _buf: String ref = String
  var _calls: USize = 0

  new create(collector: _Collector) =>
    _collector = collector

  be print(data: ByteSeq) => None
  be printv(data: ByteSeqIter) => None
  be write(data: ByteSeq) => None
  be flush() => None

  be writev(data: ByteSeqIter) =>
    for chunk in data.values() do
      _buf.append(chunk)
    end
    _calls = _calls + 1
    if _calls == 3 then
      _collector.record(0, "array-infer-from-values-interface-type-alias-element", _buf.clone())
    end

primitive AL01Run
  fun apply(collector: _Collector) =>
    let sink: OutStream = AL01Out(collector)
    sink.writev([])
    sink.writev(["foo"; "bar"])
    sink.writev(["foo"; "bar".array(); "baz"])

type _AL02Elem is (String | Array[U8] val)

interface val _AL02Elems
  fun values(): Iterator[this->_AL02Elem box]

primitive _AL02Sink
  fun apply(iter: _AL02Elems) => None

primitive AL02Run
  fun apply(out: _SyncOut) =>
    _AL02Sink([])
    _AL02Sink(["foo"; "bar"])
    _AL02Sink(["foo"; "bar".array(); "baz"])
    out.push("array-infer-from-values-local-interface-type-alias-element", "ok")

trait iso AL03T1
trait iso AL03T2
trait iso AL03T3 is AL03T1
trait iso AL03T4 is AL03T2
class iso AL03C1 is AL03T3
class iso AL03C2 is AL03T4

primitive AL03Foo
  fun apply(): (Array[AL03T1] | Array[AL03T2] | Array[AL03T3] | Array[AL03T4]) =>
    [AL03C1]

primitive AL03Run
  fun apply(out: _SyncOut) =>
    match \exhaustive\ AL03Foo()
    | let a: Array[AL03T1] => out.exit("array-infer-most-specific-from-union-of-array-types", 1)
    | let a: Array[AL03T2] => out.exit("array-infer-most-specific-from-union-of-array-types", 2)
    | let a: Array[AL03T3] => out.exit("array-infer-most-specific-from-union-of-array-types", 3)
    | let a: Array[AL03T4] => out.exit("array-infer-most-specific-from-union-of-array-types", 4)
    end

primitive _AL04A
primitive _AL04B

primitive AL04Run
  fun apply(out: _SyncOut) =>
    let arr = [_AL04A; _AL04A; _AL04B]
    try
      match arr(0)?
      | _AL04A => out.exit("array-literal-duplicate-type-union-infer", 1)
      | _AL04B => None
      end
    end

primitive _AL05A
primitive _AL05B
primitive _AL05C

primitive AL05Run
  fun apply(out: _SyncOut) =>
    let arr = [_AL05A; _AL05B; _AL05C]
    try
      match arr(0)?
      | _AL05A => out.exit("array-literal-triple-union-infer", 1)
      | _AL05B => None
      | _AL05C => None
      end
    end

primitive AL06P
  fun pick(n: USize): @{(U32): U32} =>
    match n
    | 0 => @{(x: U32): U32 => x + 1}
    | 1 => @{(x: U32): U32 => x + 2}
    else
      @{(x: U32): U32 => x + 3}
    end

  fun looped(n: USize): U32 =>
    var i: USize = 0
    let f =
      while i < n do
        i = i + 1
        if i == 2 then
          @{(x: U32): U32 => x * 2}
        else
          @{(x: U32): U32 => x * 3}
        end
      else
        @{(x: U32): U32 => x}
      end
    f(10)

  fun tried(fail: Bool): U32 =>
    (try
      if fail then error end
      @{(x: U32): U32 => x + 10}
    else
      @{(x: U32): U32 => x + 20}
    end)(1)

trait val AL06A
  fun a(): U32

trait val AL06B is AL06A
  fun b(): U32

class val AL06C is AL06B
  fun a(): U32 => 5
  fun b(): U32 => 10

class val AL06D is AL06B
  new val create() => None
  fun a(): U32 => 7
  fun b(): U32 => 20

// Each AL06B is an AL06A, so AL06B and (AL06A & AL06B) are equivalent.
primitive AL06Equivalent
  fun param(c: Bool, x: AL06B): U32 =>
    (if c then
      @{(y: (AL06A & AL06B)): U32 => y.a() + y.b()}
    else
      @{(y: AL06B): U32 => y.b()}
    end)(x)

  fun result(c: Bool, x: AL06B): U32 =>
    let r =
      (if c then
        @{(y: AL06B): (AL06A & AL06B) => y}
      else
        @{(y: AL06B): AL06B => AL06D}
      end)(x)
    r.a() + r.b()

  fun element(c: Bool, x: AL06B): U32 =>
    (if c then
      @{(y: (U32, (AL06A & AL06B))): U32 => y._1 + y._2.a()}
    else
      @{(y: (U32, AL06B)): U32 => y._1 + y._2.b()}
    end)((100, x))

  fun type_argument(c: Bool, x: AL06B): U32 =>
    (if c then
      @{(y: Array[AL06B]): U32 => try y(0)?.a() else 0 end}
    else
      @{(y: Array[(AL06A & AL06B)]): U32 => try y(0)?.b() else 0 end}
    end)([x])

primitive AL06Run
  fun apply(env: Env, out: _SyncOut) =>
    let two = env.args.size() + 1
    let direct =
      (if two == 2 then
        @{(x: U32): U32 => x + 1}
      else
        @{(x: U32): U32 => x + 2}
      end)(5)
    out.push("bare-lambda-control-flow-value", direct.string())

    let held = @{(x: U32): U32 => x + 100}
    let f = if two == 2 then held else @{(x: U32): U32 => x + 200} end
    out.push("bare-lambda-control-flow-value", f(5).string())
    let g = if two == 3 then held else @{(x: U32): U32 => x + 200} end
    out.push("bare-lambda-control-flow-value", g(5).string())

    out.push("bare-lambda-control-flow-value", AL06P.pick(0)(5).string())
    out.push("bare-lambda-control-flow-value", AL06P.pick(1)(5).string())
    out.push("bare-lambda-control-flow-value", AL06P.pick(2)(5).string())
    out.push("bare-lambda-control-flow-value", AL06P.looped(0).string())
    out.push("bare-lambda-control-flow-value", AL06P.looped(1).string())
    out.push("bare-lambda-control-flow-value", AL06P.looped(2).string())
    out.push("bare-lambda-control-flow-value", AL06P.tried(false).string())
    out.push("bare-lambda-control-flow-value", AL06P.tried(true).string())

    for c in [true; false].values() do
      let x: AL06B = AL06C
      out.push("bare-lambda-control-flow-value",
        AL06Equivalent.param(c, x).string() + " " +
        AL06Equivalent.result(c, x).string() + " " +
        AL06Equivalent.element(c, x).string() + " " +
        AL06Equivalent.type_argument(c, x).string())
    end

class AL07C[B: Stringable val]
  fun f[A: Any val](c: Bool, a: Array[A] val, b: B): String =>
    let g =
      if c then
        @{(a: Array[A] val, b: B): String => b.string() + a.size().string()}
      else
        @{(a: Array[A] val, b: B): String => a.size().string() + b.string()}
      end
    let h = {(x: Array[A] val): USize =>
      (if x.size() > 1 then
        @{(a: Array[A] val): USize => a.size() * 10}
      else
        @{(a: Array[A] val): USize => a.size() * 100}
      end)(x) }
    g(a, b) + ":" + h(a).string()

  fun n[A: Any val](c: Bool, a: A): USize =>
    iftype A <: U32 then
      (if c then
        @{(a: A): A => a}
      else
        @{(a: A): A => let b = a; b}
      end)(a).usize()
    else
      0
    end

primitive AL07Run
  fun apply(out: _SyncOut) =>
    out.push("bare-lambda-control-flow-value-generic", AL07C[U8].f[U16](true, [1; 2], 7))
    out.push("bare-lambda-control-flow-value-generic", AL07C[String].f[Bool](false, [true], "s"))
    out.push("bare-lambda-control-flow-value-generic", AL07C[U8].n[U32](false, 42).string())
    out.push("bare-lambda-control-flow-value-generic", AL07C[U8].n[String](false, "").string())

interface AL08Named
  fun name_al08(): String

class AL08N is AL08Named
  let _n: String
  new val create(n: String) => _n = n
  fun name_al08(): String => _n

class AL08Holder[A]
  let item: A
  new create(a: A) => item = consume a
  fun get(): this->A => item

interface AL08NameFn
  fun apply(): String

interface AL08Getter[T]
  fun apply(): box->T

primitive AL08Captures
  fun by_object[T: AL08Named #read](xs: ReadSeq[T]): AL08Getter[T] ? =>
    let x = xs(0)?
    object
      fun apply(): box->T => x
    end

  fun by_lambda[T: AL08Named #read](xs: ReadSeq[T]): AL08NameFn ? =>
    let x = xs(1)?
    {()(x): String => x.name_al08()}

  fun by_value_capture[T: AL08Named #read](xs: ReadSeq[T]): AL08NameFn ? =>
    let x = xs(2)?
    {()(y = x): String => y.name_al08()}

  fun by_partial_application[T: AL08Named #read](xs: ReadSeq[T]): AL08NameFn ? =>
    let x = xs(3)?
    x~name_al08()

  fun by_method_result[T: AL08Named #read](h: AL08Holder[T] box): String =>
    let get = h~get()
    get().name_al08()

primitive AL08Run
  fun apply(out: _SyncOut) =>
    let xs: Array[AL08N val] val =
      [AL08N("object"); AL08N("lambda"); AL08N("value capture"); AL08N("partial application")]

    try
      out.push("capture-viewpoint-through-class-type", AL08Captures.by_object[AL08N val](xs)?().name_al08())
      out.push("capture-viewpoint-through-class-type", AL08Captures.by_lambda[AL08N val](xs)?())
      out.push("capture-viewpoint-through-class-type", AL08Captures.by_value_capture[AL08N val](xs)?())
      out.push("capture-viewpoint-through-class-type", AL08Captures.by_partial_application[AL08N val](xs)?())
    end

    let h = AL08Holder[AL08N val](AL08N("method result"))
    out.push("capture-viewpoint-through-class-type", AL08Captures.by_method_result[AL08N val](h))

primitive AL09Run
  fun apply(out: _SyncOut) =>
    AL09Bar.take_foo(AL09Foo)
    AL09Bar.take_foo_val(AL09Foo)
    let qux: AL09Foo iso = AL09Foo

    AL09Bar.take_foo(AL09Foo.from_u8(88))
    AL09Bar.take_foo_val(AL09Foo.from_u8(88))
    let bar: AL09Foo iso = AL09Foo.from_u8(88)

    let x = String
    let y: String ref = x

    if not _check_declared_positions() then
      out.exit("ctor-autorecover", 1); return
    end
    out.push("ctor-autorecover", "ok")

  fun _check_declared_positions(): Bool =>
    let r1 = AL09ResultMaker.make_val(11)
    let r2 = AL09ResultMaker.early_return(true, 22)
    let r3 = AL09ResultMaker.early_return(false, 22)
    let r4: AL09ResultVal iso = AL09ResultMaker.make_iso(24)
    let r5: AL09ResultVal trn = AL09ResultMaker.make_trn(25)
    if (r1.n != 11) or (r2.n != 22) or (r3.n != 23) or (r4.n != 24) or
      (r5.n != 25)
    then
      return false
    end

    let d1 = AL09DefaultCaller.take()
    let d2 = AL09DefaultCaller.take_branch()
    if (d1 != 31) or (d2 != 32) then
      return false
    end

    let b1a = AL09BranchCases.from_if(true, 41)
    let b1b = AL09BranchCases.from_if(false, 41)
    let b2a = AL09BranchCases.from_match(true, 42)
    let b2b = AL09BranchCases.from_match(false, 42)
    let b3 = AL09BranchCases.from_try(43)
    let b4a = AL09BranchCases.from_while(true, 44)
    let b4b = AL09BranchCases.from_while(false, 44)
    let b5a = AL09BranchCases.from_repeat(45)
    let b5b = AL09BranchCases.from_repeat(0)
    let b6 = AL09BranchCases.from_with(46)
    if (b1a.n != 41) or (b1b.n != 0) or (b2a.n != 0) or (b2b.n != 42) or
      (b3.n != 43) or (b4a.n != 44) or (b4b.n != 0) or (b5a.n != 45) or
      (b5b.n != 0) or (b6.n != 46)
    then
      return false
    end

    let s_existing: AL09StructVal val = AL09StructVal(70)
    let s1 = AL09StructCases.pick(true, s_existing, 71)
    let s2 = AL09StructCases.pick(false, s_existing, 71)
    if (s1.n != 71) or (s2.n != 70) then
      return false
    end

    let s3 = AL09StructCases.recovered(true, s_existing, 72)
    let s4 = AL09StructCases.recovered(false, s_existing, 72)
    if (s3.n != 72) or (s4.n != 70) or
      (AL09StructCases.recovered_local(true, s_existing, 73) != 73) or
      (AL09StructCases.recovered_local(false, s_existing, 73) != 70) or
      (AL09StructCases.recovered_local(true, s_existing, 0) != 70) or
      (AL09StructCases.recovered_break(true, s_existing, 74) != 74) or
      (AL09StructCases.recovered_break(false, s_existing, 74) != 70)
    then
      return false
    end

    let i1 = AL09IftypeCases[U8].nested(true, s_existing, 75)
    let i2 = AL09IftypeCases[U16].nested(true, s_existing, 75)
    let i3 = AL09IftypeCases[U8].nested(false, s_existing, 75)
    let i4 = AL09IftypeCases[U8].in_loop(76)
    let i5 = AL09IftypeCases[U16].in_loop(76)
    if (i1.n != 75) or (i2.n != 70) or (i3.n != 77) or (i4.n != 76) or
      (i5.n != 78)
    then
      return false
    end

    let g_existing: AL09GenericStruct[U8] val = AL09GenericStruct[U8](80)
    if (AL09InferredCases.pick(true, g_existing, 81) != 81) or
      (AL09InferredCases.pick(false, g_existing, 81) != 80)
    then
      return false
    end

    let arr1 = [as AL09ArrayVal val: AL09ArrayVal(51); AL09ArrayVal(52)]
    let arr2: Array[AL09ArrayVal val] = [AL09ArrayVal(53)]
    try
      if (arr1(0)?.n != 51) or (arr1(1)?.n != 52) or (arr2(0)?.n != 53) then
        return false
      end
    else
      return false
    end

    let fallback_val: AL09ViewVal val = AL09ViewVal(60)
    let v1 = AL09ViewCases[AL09KeyVal val].branch(fallback_val, 61)
    let v2 = AL09ViewCases[AL09KeyVal val].early(fallback_val, 62)
    let fallback_ref: AL09ViewVal ref = AL09ViewVal(63)
    let v3 = AL09ViewCases[AL09KeyVal ref].branch(fallback_ref, 64)
    let v4 = AL09ViewCases[AL09KeyVal ref].early(fallback_ref, 65)
    (v1.n == 61) and (v2.n == 62) and (v3.n == 63) and (v4.n == 63)

class AL09ResultVal
  let n: U8

  new create(n': U8) =>
    n = n'

primitive AL09ResultMaker
  fun make_val(n: U8): AL09ResultVal val =>
    AL09ResultVal(n)

  fun make_iso(n: U8): AL09ResultVal iso^ =>
    AL09ResultVal(n)

  fun make_trn(n: U8): AL09ResultVal trn^ =>
    AL09ResultVal(n)

  fun early_return(flag: Bool, n: U8): AL09ResultVal val =>
    if flag then return AL09ResultVal(n) end
    AL09ResultVal(n + 1)

class AL09DefaultVal
  let n: U8

  new create(n': U8) =>
    n = n'

primitive AL09DefaultCaller
  fun take(v: AL09DefaultVal val = AL09DefaultVal(31)): U8 =>
    v.n

  fun take_branch(
    v: AL09DefaultVal val = if true then AL09DefaultVal(32) else AL09DefaultVal(0) end)
    : U8
  =>
    v.n

class AL09BranchVal
  let n: U8

  new create(n': U8) =>
    n = n'

  new partial_fail() ? =>
    n = 0
    error

class AL09BranchDisposable
  new ref create() =>
    None

  fun dispose() =>
    None

primitive AL09BranchCases
  fun from_if(flag: Bool, n: U8): AL09BranchVal val =>
    if flag then AL09BranchVal(n) else AL09BranchVal(0) end

  fun from_match(flag: Bool, n: U8): AL09BranchVal val =>
    match flag
    | true => AL09BranchVal(0)
    | false => AL09BranchVal(n)
    end

  fun from_try(n: U8): AL09BranchVal val =>
    try AL09BranchVal.partial_fail()? else AL09BranchVal(n) end

  fun from_while(flag: Bool, n: U8): AL09BranchVal val =>
    while flag do break AL09BranchVal(n) else AL09BranchVal(0) end

  fun from_repeat(n: U8): AL09BranchVal val =>
    repeat
      if n == 0 then continue else break AL09BranchVal(n) end
    until true
    else
      AL09BranchVal(0)
    end

  fun from_with(n: U8): AL09BranchVal val =>
    with d = AL09BranchDisposable do AL09BranchVal(n) end

struct AL09StructVal
  let n: U8

  new create(n': U8) =>
    n = n'

primitive AL09StructCases
  fun pick(flag: Bool, existing: AL09StructVal val, n: U8): AL09StructVal val =>
    if flag then AL09StructVal(n) else existing end

  fun recovered(flag: Bool, existing: AL09StructVal val, n: U8)
    : AL09StructVal val
  =>
    recover val if flag then AL09StructVal(n) else existing end end

  fun recovered_local(flag: Bool, existing: AL09StructVal val, n: U8): U8 =>
    let s =
      recover
        let made: AL09StructVal ref = AL09StructVal(n)
        match n
        | 0 => existing
        else
          if flag then made else existing end
        end
      end
    s.n

  fun recovered_break(flag: Bool, existing: AL09StructVal val, n: U8): U8 =>
    let s =
      recover
        while true do
          break if flag then AL09StructVal(n) else existing end
        else
          existing
        end
      end
    s.n

primitive AL09IftypeCases[A]
  fun nested(flag: Bool, existing: AL09StructVal val, n: U8)
    : AL09StructVal val
  =>
    if flag then
      iftype A <: U8 then AL09StructVal(n) else existing end
    else
      AL09StructVal(77)
    end

  fun in_loop(n: U8): AL09ResultVal val =>
    while true do
      break iftype A <: U8 then AL09ResultVal(n) else AL09ResultVal(78) end
    else
      AL09ResultVal(0)
    end

struct AL09GenericStruct[A]
  let n: U8

  new create(n': U8) =>
    n = n'

primitive AL09InferredCases
  fun pick(flag: Bool, existing: AL09GenericStruct[U8] val, n: U8): U8 =>
    second(U8(0), if flag then AL09GenericStruct[U8](n) else existing end).n

  fun second[A](x: A, y: AL09GenericStruct[A] val): AL09GenericStruct[A] val =>
    y

class AL09ArrayVal
  let n: U8

  new create(n': U8) =>
    n = n'

class AL09KeyVal

class AL09ViewVal
  let n: U8

  new create(n': U8) =>
    n = n'

primitive AL09ViewCases[A: AL09KeyVal #read]
  fun branch(fallback: A->AL09ViewVal ref, n: U8): A->AL09ViewVal ref =>
    iftype A <: AL09KeyVal val then AL09ViewVal(n) else fallback end

  fun early(fallback: A->AL09ViewVal ref, n: U8): A->AL09ViewVal ref =>
    iftype A <: AL09KeyVal val then return AL09ViewVal(n) end
    fallback

class AL09Foo
  new create() =>
    None
  new ref from_u8(v: U8) =>
    None
  new ref from_str(s: String ref) =>
    None

primitive AL09Bar
  fun take_foo(foo: AL09Foo iso) =>
    None

  fun take_foo_val(foo: AL09Foo val) =>
    None

primitive AL10Run
  fun apply(out: _SyncOut) =>
    AL10A.create().f()
    out.push("ctor-autorecover-this", "ok")

class AL10A
  fun f() =>
    let a = create()

interface AL11Pinger
  fun ping_al11()

class AL11Quiet is AL11Pinger
  fun ping_al11() => None

class AL11G[A: Any val]
  new create() => None
  fun g(p: AL11Pinger box) =>
    iftype A <: String then p.ping_al11() end

actor AL11C
  let _p: AL11Quiet = AL11Quiet
  new create() => None
  fun _final() => AL11G[U8].g(_p)

primitive AL11Run
  fun apply(out: _SyncOut) =>
    AL11C
    out.push("final-calls-generic-method-with-dead-sending-branch", "ok")

primitive AL12Q
  fun h[A: String tag](a: A): Bool =>
    iftype A <: String ref then false else true end

  fun g[B: String #alias](b: B): Bool => h(b)

  fun hb[A: String box](a: A): Bool =>
    iftype A <: String ref then false else true end

  fun gr[B: String ref](b: B): Bool => hb(b)

primitive AL12Run
  fun apply(out: _SyncOut) =>
    let s: String ref = String
    let ok = AL12Q.g[String ref](s) and AL12Q.gr[String ref](s)
    out.exit("infer-widened-typeparam-keeps-capability", if ok then 0 else 1 end)

class AL13C
  var x: U8 = 3

  fun iso f(): U8 =>
    let l = {ref()(x, a: AL13C iso = consume this): U8 => x + a.x}
    l()

primitive AL13Run
  fun apply(out: _SyncOut) =>
    out.push("lambda-field-capture-before-consume-this", (recover iso AL13C end).f().string())

class AL14Container[A: Stringable #read]
  var _value: A

  new create(value: A) =>
    _value = value

  fun box apply(f: {(this->A)}) =>
    f(_value)

primitive AL14Run
  fun apply(collector: _Collector) =>
    let c: AL14Container[String ref] ref = AL14Container[String ref]("hello".clone())
    c({(s: String box) =>
      if s == "hello" then
        collector.record(1, "lambda-type-this-viewpoint", "1")
      else
        collector.record(1, "lambda-type-this-viewpoint", "0")
      end
    })

class AL15Runner
  new create(out: _SyncOut) =>
    let f = {() => if true then return None end}
    out.push("lambda-with-return-in-constructor", "ok")

primitive AL15Run
  fun apply(out: _SyncOut) =>
    AL15Runner(out)

class AL16Bar
  new create() => None

actor AL16Runner
  let _collector: _Collector

  new create(collector: _Collector) =>
    _collector = collector
    let mk = AL16Bar~create()
    let b = mk()

    let mk_val: {(): AL16Bar ref^} val = AL16Bar~create()
    let b2 = mk_val()

    this.take_factory(AL16Bar~create())

  be take_factory(factory: {(): AL16Bar ref^} val) =>
    let b = factory()
    _collector.record(2, "partial-application-constructor-cap", "42")

primitive AL16Run
  fun apply(collector: _Collector) =>
    AL16Runner(collector)

class AL17Log
  let _out: _SyncOut

  new create(out: _SyncOut) =>
    _out = out

  fun ref add(s: String, k: U64 = 0): AL17Log =>
    _out.push("string-concat-literal-folding", "add(" + s + ", " + k.string() + ")")
    this

  fun ref add_partial(s: String): AL17Log ? =>
    _out.push("string-concat-literal-folding", "add_partial(" + s + ")")
    if s == "error" then error end
    this

primitive AL17Run
  fun apply(out: _SyncOut) =>
    let log = AL17Log(out)

    out.push("string-concat-literal-folding", "operators")
    log + "a" + "b"
    out.push("string-concat-literal-folding", "explicit call")
    log.add("a") + "b"
    out.push("string-concat-literal-folding", "named argument")
    log.add("a" where k = 42) + "b"

    try
      out.push("string-concat-literal-folding", "partial first")
      log +? "a" + "b"
      out.push("string-concat-literal-folding", "partial second")
      log + "a" +? "b"
      out.push("string-concat-literal-folding", "error in the first call")
      log +? "error" + "b"
      out.push("string-concat-literal-folding", "not reached")
    else
      out.push("string-concat-literal-folding", "error")
    end

    let x = "x"
    out.push("string-concat-literal-folding", x + "a" + "b")
    out.push("string-concat-literal-folding", "a" + "b" + x + "c" + "d")
    out.push("string-concat-literal-folding", x + "" + "")
    out.push("string-concat-literal-folding", (x + "a\0" + "b").size().string())

    out.push("string-concat-literal-folding", (let y: String = "y"; y) + "a" + "b")
    out.push("string-concat-literal-folding", (match x | let m: String => m end) + "a" + "b")

class AL18Box
  var f: U32 = 0

class AL18Holder
  var f: U32
  embed _b: AL18Box = AL18Box
  let _out: _SyncOut

  new create(out: _SyncOut) =>
    _out = out
    (f, this.helper().f) = (10, 20)

  fun ref helper(): AL18Box =>
    _out.push("tuple-assign-evaluation-order", "ctor f=" + f.string())
    _b

class AL18Runner
  let _out: _SyncOut
  embed _b: AL18Box = AL18Box

  new create(out: _SyncOut) =>
    _out = out

    _out.push("tuple-assign-evaluation-order", "-- rhs then lhs order --")
    (_target("lhs1").f, (_target("lhs2").f, _target("lhs3").f)) =
      (_val("rhs1", 1), (_val("rhs2", 2), _val("rhs3", 3)))

    _out.push("tuple-assign-evaluation-order", "-- earlier target defines local --")
    var x: U32
    (x, _pick("x", x).f) = (10, 20)
    (var w: U32, _pick("w", w).f) = (30, 40)

    _out.push("tuple-assign-evaluation-order", "-- earlier target consumes and later reassigns --")
    var y: String iso = recover String .> append("old") end
    (_steal(consume y).f, y) = (1, recover String .> append("new") end)
    _out.push("tuple-assign-evaluation-order", "after reassign: " + (consume y))

    _out.push("tuple-assign-evaluation-order", "-- earlier target restores consumed local --")
    var z: String trn = recover trn String .> append("first") end
    let taken: String val = consume z
    _out.push("tuple-assign-evaluation-order", "taken: " + taken)
    (z, _peek(z).f) = (recover trn String .> append("restored") end, 2)
    let final_z: String val = consume z
    _out.push("tuple-assign-evaluation-order", "after restore: " + final_z)

    _out.push("tuple-assign-evaluation-order", "-- earlier target initializes constructor field --")
    AL18Holder(_out)

  fun ref _val(label: String, n: U32): U32 =>
    _out.push("tuple-assign-evaluation-order", label)
    n

  fun ref _target(label: String): AL18Box =>
    _out.push("tuple-assign-evaluation-order", label)
    _b

  fun ref _pick(label: String, n: U32): AL18Box =>
    _out.push("tuple-assign-evaluation-order", label + "=" + n.string())
    _b

  fun ref _steal(s: String iso): AL18Box =>
    _out.push("tuple-assign-evaluation-order", "steal: " + (consume s))
    _b

  fun ref _peek(s: String box): AL18Box =>
    _out.push("tuple-assign-evaluation-order", "peek: " + s.clone())
    _b

primitive AL18Run
  fun apply(out: _SyncOut) =>
    AL18Runner(out)

// Regression tests for ponylang/ponyc#8582: default arguments with `this->`
// in partial applications, and `this->` in lambdas inside field initialisers
// and non-`box` methods.
class AL19S

interface AL19H
  fun box apply(a: this->String ref): USize

class AL19C
  let h: AL19H box =
    {(a: this->String ref): USize => a.size() }

  fun m(k: U8, a: Any box = Array[this->AL19S ref]): USize =>
    match a
    | let z: Array[this->AL19S ref] box => 1
    else
      0
    end

  fun run_partial(): USize =>
    let g = this~m()
    g(1)

  fun ref run_lambda(): USize =>
    let g = {(x: this->String ref): USize => x.size() }
    g("hi")

primitive AL19Run
  fun apply(out: _SyncOut) =>
    let r: AL19C ref = AL19C
    let v: AL19C val = recover AL19C end
    let b: AL19C box = r
    out.push(
      "partial-default-this-and-lambda-this",
      r.run_partial().string() + " " + v.run_partial().string() + " " +
        b.run_partial().string() + " " + r.h("abc").string() + " " +
        r.run_lambda().string())

interface AL20Mix[A]
  fun box apply(x: this->A): this->A

class AL20Holder
  fun box mk_t_share[T: Any #share](): {(this->T): this->T} val =>
    {(x) => x} val

  fun box mk_iso_alias(): {(this->String iso!): this->String iso!} val =>
    {(x) => x} val

  fun box mk_val_nested():
    {(val->this->String ref): val->this->String ref} val
  =>
    {(x) => x} val

  fun box mk_this_val_param[T: Any #read]():
    {(this->val->T): this->val->T} val
  =>
    {(x) => x} val

  fun box mk_iftype_val[T: Any #read](): Any val =>
    iftype T <: Any val then
      let f: {(this->T): this->T} val = {(x) => x} val
      f
    else
      None
    end

  fun box mk_varying(): {(this->String ref): this->String ref} val =>
    {(x) => x} val

  fun box mk_val_iso():
    {(val->this->String iso): val->this->String iso} val
  =>
    {(x) => x} val

primitive AL20Run
  fun _run_mix[T: Any #share](x: T): T =>
    let f: AL20Mix[T] val = {tag(a) => a} val
    f(x)

  fun apply(out: _SyncOut) =>
    let r: AL20Holder ref = AL20Holder
    let v: AL20Holder val = recover AL20Holder end
    let b: AL20Holder box = r

    out.push("invariant-this-viewpoint", "t_share=" +
      (r.mk_t_share[String val]() is v.mk_t_share[String val]()).string())
    out.push("invariant-this-viewpoint", "iso_alias=" +
      (r.mk_iso_alias() is v.mk_iso_alias()).string())
    out.push("invariant-this-viewpoint", "val_nested=" +
      (r.mk_val_nested() is v.mk_val_nested()).string())
    out.push("invariant-this-viewpoint", "this_val_param=" +
      (r.mk_this_val_param[String ref]() is v.mk_this_val_param[String ref]())
        .string())
    out.push("invariant-this-viewpoint", "iftype_val=" +
      (r.mk_iftype_val[String val]() is v.mk_iftype_val[String val]()).string())
    out.push("invariant-this-viewpoint", "varying=" +
      (r.mk_varying() is v.mk_varying()).string())
    out.push("invariant-this-viewpoint", "val_iso=" +
      (r.mk_val_iso() is b.mk_val_iso()).string())

    let f_val: AL20Mix[String val] val = {tag(x) => x} val
    let f_iso_alias: AL20Mix[String iso!] val = {tag(x) => x} val
    let s_tag: String tag = "ok"
    out.push("invariant-this-viewpoint", "smi=" +
      _run_mix[String val]("hi") + "," + f_val("lo") + "," +
      (f_iso_alias(s_tag) is s_tag).string())

type AL21First is {[X: Any val]({(X): String} val, X, U8): String} val
type AL21Second is {[X: Any val]({(U8): String} val, X, U16): String} val

primitive AL21P
  fun chosen(): (AL21First | AL21Second) =>
    {[Y: Any val](show: {(Y): String} val, y: Y, n) =>
      show(y) + "," + n.string() + "," + (n + 255).string()}

primitive AL21Run
  fun apply(out: _SyncOut) =>
    let label = "lambda-typeparam-in-written-lambda-type"
    match AL21P.chosen()
    | let f: AL21First =>
      out.push(label, f[U32]({(x: U32): String => x.string()}, 70000, 2))
      out.push(label, f[String]({(x: String): String => x}, "text", 3))
    else
      out.push(label, "wrong type")
    end

// A value of type (AL22Sub ref | AL22Super box) is always an AL22Super box.
trait AL22Super
  fun box m(x: U8 = 1, y: U8 = 2): String =>
    x.string() + "-" + y.string()

class AL22Sub is AL22Super
  let n: U8 = 7
  fun box m(y: U8 = 3, x: U8 = 4): String =>
    y.string() + "/" + x.string()

actor AL22Actor
  be take(x: (AL22Sub ref | AL22Sub tag), collector: _Collector,
    same: AL22Sub tag)
  =>
    collector.record(3, "union-that-can-be-sent", (x is same).string())

primitive AL22Run
  fun apply(collector: _Collector, out: _SyncOut) =>
    let label = "method-of-union-with-redundant-member"
    let c: (AL22Sub ref | AL22Super box) = AL22Sub
    out.push(label, c.m(where y = 5) + " " + (c~m(where y = 5))())
    out.push(label, (c.>m(where y = 5) is c).string())

    // Only an alias of this one has a member that includes the other one.
    let t: (AL22Sub ref | AL22Super trn) = AL22Sub
    out.push(label, (t~m(where y = 6))())

    let pair: (AL22Sub val, AL22Sub val) =
      recover
        let u: (AL22Sub ref | AL22Sub box) = AL22Sub
        (u, u)
      end
    out.push("recover-union-with-redundant-member",
      (pair._1.n + pair._2.n).string())

    let sub: AL22Sub = AL22Sub
    AL22Actor.take(sub, collector, sub)
