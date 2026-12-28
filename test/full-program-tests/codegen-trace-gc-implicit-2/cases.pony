class GU01C
  let s: String
  new create(i: USize) => s = GU01Text(i)

primitive GU01Text
  fun apply(i: USize): String =>
    recover String .> append("made at ") .> append(i.string()) end

primitive GU01Garbage
  fun apply() =>
    let junk = Array[String]
    var i: USize = 0
    while i < 20000 do
      junk.push(recover String .> append("junk in ") .> append(i.string()) end)
      i = i + 1
    end

type GU01Ref is (((U8 | None), GU01C ref) | (U8, GU01C tag))
type GU01Val is (((U8 | None), GU01C val) | (U8, GU01C tag))
type GU01Readable is ((GU01Ref, USize) | None)
type GU01Opaque is ((((U8 | None), GU01C tag), USize) | None)
type GU01Deep is (((GU01Ref, U8), USize) | None)

actor GU01Keeper
  let _vals: Array[((GU01Val, USize) | None)] = _vals.create()
  let _runner: _Runner
  let _idx: USize
  let _main_ok: Bool
  let _main_detail: String

  new create(runner: _Runner, idx: USize, main_ok: Bool, main_detail: String) =>
    _runner = runner
    _idx = idx
    _main_ok = main_ok
    _main_detail = main_detail

  be take(t: ((GU01Val, USize) | None)) => _vals.push(t)

  be churn(n: USize) =>
    GU01Garbage()
    if n > 0 then churn(n - 1) else check() end

  fun check() =>
    var good: USize = 0
    for t in _vals.values() do
      match t
      | ((None, let c: GU01C val), let i: USize) =>
        if c.s == GU01Text(i) then good = good + 1 end
      end
    end
    _runner.done(
      _idx, _main_ok and (good == 500),
      _main_detail + " sent=" + good.string())

actor GU01Main
  // Do not reorder: the reach pass must visit _opaque (tag) before _refs so
  // _refs fails if GU01Opaque and GU01Readable share a trace function.
  let _opaque: Array[GU01Opaque] = _opaque.create()
  let _refs: Array[GU01Readable] = _refs.create()
  let _deep: Array[GU01Deep] = _deep.create()
  var _field: GU01Readable = None
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    var i: USize = 0
    while i < 500 do
      _opaque.push(((None, GU01C(i)), i))
      _refs.push(((None, GU01C(i)), i))
      _deep.push((((None, GU01C(i)), 1), i))
      i = i + 1
    end
    _field = ((None, GU01C(i)), i)
    churn(20)

  be churn(n: USize) =>
    GU01Garbage()
    if n > 0 then churn(n - 1) else check() end

  fun good(t: this->GU01Readable): USize =>
    match t
    | ((None, let c: GU01C box), let i: USize) =>
      if c.s == GU01Text(i) then 1 else 0 end
    else
      0
    end

  fun check() =>
    var refs: USize = 0
    for t in _refs.values() do refs = refs + good(t) end
    let field_good = good(_field)

    var deep: USize = 0
    for t in _deep.values() do
      match t
      | (((None, let c: GU01C box), _), let i: USize) =>
        if c.s == GU01Text(i) then deep = deep + 1 end
      end
    end
    let opaque_sz = _opaque.size()
    let main_ok =
      (refs == 500) and (field_good == 1) and (deep == 500) and
      (opaque_sz == 500)
    let detail: String =
      "array=" + refs.string() + " field=" + field_good.string() +
      " deep=" + deep.string() + " opaque=" + opaque_sz.string()

    let keeper = GU01Keeper(_runner, _idx, main_ok, detail)
    var i: USize = 0
    while i < 500 do
      keeper.take(((None, recover val GU01C(i) end), i))
      i = i + 1
    end
    keeper.churn(20)

class GU02C
  let s: String
  new create(i: USize) => s = GU02Text(i)

primitive GU02Text
  fun apply(i: USize): String =>
    recover String .> append("made at ") .> append(i.string()) end

primitive GU02Garbage
  fun apply() =>
    let junk = Array[String]
    var i: USize = 0
    while i < 20000 do
      junk.push(recover String .> append("junk in ") .> append(i.string()) end)
      i = i + 1
    end

type GU02Ref is (((U8 | None), GU02C ref) | (U8, GU02C tag))

actor GU02Main
  let _direct: Array[(GU02Ref | None)] = _direct.create()
  let _through_ref: Array[(GU02Ref | None)] = _through_ref.create()
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    var i: USize = 0
    while i < 500 do
      _direct.push((None, GU02C(i)))
      let r: GU02Ref = (None, GU02C(i))
      _through_ref.push(r)
      i = i + 1
    end
    churn(20)

  be churn(n: USize) =>
    GU02Garbage()
    if n > 0 then churn(n - 1) else check() end

  fun check() =>
    let direct = count(_direct)
    let through_ref = count(_through_ref)
    _runner.done(
      _idx, (direct == 500) and (through_ref == 500),
      "direct=" + direct.string() + " through_ref=" + through_ref.string())

  fun count(all: Array[(GU02Ref | None)] box): USize =>
    var good: USize = 0
    for (i, t) in all.pairs() do
      match t
      | (None, let c: GU02C box) =>
        if c.s == GU02Text(i) then good = good + 1 end
      end
    end
    good

class GU03C
  let s: String
  new create(i: USize) => s = GU03Text(i)

struct GU03S
  let s: String
  new create(i: USize) => s = GU03Text(i)

primitive GU03Text
  fun apply(i: USize): String =>
    recover String .> append("made at ") .> append(i.string()) end

primitive GU03Garbage
  fun apply() =>
    let junk = Array[String]
    var i: USize = 0
    while i < 20000 do
      junk.push(recover String .> append("junk in ") .> append(i.string()) end)
      i = i + 1
    end

type GU03Ref is (((U8 | None), GU03C ref) | (U8, GU03C tag))
type GU03Val is (((U8 | None), GU03C val) | (U8, GU03C tag))
type GU03StructRef is (((U8 | None), GU03S ref) | (U8, GU03S tag))
type GU03StructVal is (((U8 | None), GU03S val) | (U8, GU03S tag))

actor GU03Keeper
  let _vals: Array[GU03Val] = _vals.create()
  let _runner: _Runner
  let _idx: USize
  let _main_ok: Bool
  let _main_detail: String

  new create(runner: _Runner, idx: USize, main_ok: Bool, main_detail: String) =>
    _runner = runner
    _idx = idx
    _main_ok = main_ok
    _main_detail = main_detail

  be take(t: GU03Val) => _vals.push(t)

  be churn(n: USize) =>
    GU03Garbage()
    if n > 0 then churn(n - 1) else check() end

  fun check() =>
    var good: USize = 0
    for (i, t) in _vals.pairs() do
      match t
      | (None, let c: GU03C val) =>
        if c.s == GU03Text(i) then good = good + 1 end
      end
    end
    _runner.done(
      _idx, _main_ok and (good == 500),
      _main_detail + " sent=" + good.string())

actor GU03Main
  let _refs: Array[GU03Ref] = _refs.create()
  let _struct_refs: Array[GU03StructRef] = _struct_refs.create()
  let _struct_vals: Array[GU03StructVal] = _struct_vals.create()
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    var i: USize = 0
    while i < 500 do
      _refs.push((None, GU03C(i)))
      _struct_refs.push((None, GU03S(i)))
      _struct_vals.push((None, recover val GU03S(i) end))
      i = i + 1
    end
    churn(20)

  be churn(n: USize) =>
    GU03Garbage()
    if n > 0 then churn(n - 1) else check() end

  fun check() =>
    var class_ref: USize = 0
    for (i, t) in _refs.pairs() do
      match t
      | (None, let c: GU03C box) =>
        if c.s == GU03Text(i) then class_ref = class_ref + 1 end
      end
    end

    var struct_ref: USize = 0
    for (i, t) in _struct_refs.pairs() do
      match t
      | (None, let c: GU03S box) =>
        if c.s == GU03Text(i) then struct_ref = struct_ref + 1 end
      end
    end

    var struct_val: USize = 0
    for (i, t) in _struct_vals.pairs() do
      match t
      | (None, let c: GU03S box) =>
        if c.s == GU03Text(i) then struct_val = struct_val + 1 end
      end
    end

    let main_ok =
      (class_ref == 500) and (struct_ref == 500) and (struct_val == 500)
    let detail: String =
      "class_ref=" + class_ref.string() +
      " struct_ref=" + struct_ref.string() +
      " struct_val=" + struct_val.string()

    let keeper = GU03Keeper(_runner, _idx, main_ok, detail)
    var i: USize = 0
    while i < 500 do
      keeper.take((None, recover val GU03C(i) end))
      i = i + 1
    end
    keeper.churn(20)

primitive GU04Churn
  fun apply() =>
    var i: USize = 0
    while i < 2000 do
      let s = String(256)
      s.append("zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz")
      i = i + 1
    end

primitive GU04Exp
  fun apply(): String val =>
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789abcdefghijklmnopqrstuvwxyz"

// Distinct wrapper keeps this case's tuple type separate from other cases.
class val GU04Payload
  let text: String val
  new val create(text': String val) => text = text'

actor GU04Main
  var _held: (((GU04Payload val, (USize | U8)), U32) | None) = None
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    let payload: GU04Payload val =
      GU04Payload(recover val String .> append(GU04Exp()) end)
    let p: ((GU04Payload val, USize) | (GU04Payload val, U8)) =
      (payload, USize(1))
    let t: (((GU04Payload val, USize) | (GU04Payload val, U8)), U32) = (p, 7)
    _held = t
    churn(0)

  be churn(n: USize) =>
    GU04Churn()
    if n < 200 then
      churn(n + 1)
    else
      match _held
      | ((let p: GU04Payload val, let k: (USize | U8)), let j: U32) =>
        _runner.done(_idx, p.text == GU04Exp(), "text corrupted")
      else
        _runner.done(_idx, false, "no match")
      end
    end

class GU05A

class GU05B
  let a: GU05A = GU05A

actor GU05Main
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    let x: (GU05B iso | GU05B val) = recover GU05B end
    receive(consume x)

  be receive(x: (GU05B iso | GU05B val)) =>
    _runner.done(_idx, true, "ok")

trait GU06T1
trait GU06T2

class GU06Text is (GU06T1 & GU06T2)
  let s: String ref = String .> append(GU06Exp())
  fun ok(): Bool => s == GU06Exp()

primitive GU06Churn
  fun apply() =>
    var i: USize = 0
    while i < 2000 do
      let s = String(256)
      s.append("zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz")
      i = i + 1
    end

primitive GU06Exp
  fun apply(): String val =>
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789abcdefghijklmnopqrstuvwxyz"

actor GU06Holder
  var _held: (((((GU06T1 iso & GU06T2 iso), U8) | None), U32) | None) = None
  let _main: GU06Main

  new create(main: GU06Main) =>
    _main = main

  be take(v: (((((GU06T1 iso & GU06T2 iso), U8) | None), U32) | None)) =>
    _held = consume v
    churn(0)

  be churn(n: USize) =>
    GU06Churn()
    if n < 200 then churn(n + 1) else check() end

  fun ref check() =>
    match _held = None
    | ((let t: GU06Text iso, let k: U8), let j: U32) =>
      _main.holder_done(t.ok(), "text corrupted")
    else
      _main.holder_done(false, "no match")
    end

actor GU06Main
  let _runner: _Runner
  let _idx: USize
  var _pending: USize = 2
  var _holder_ok: Bool = false
  var _holder_detail: String = "holder not finished"

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    let t: ((GU06Text iso, U8), U32) = ((recover iso GU06Text end, 1), 7)
    GU06Holder(this).take(consume t)
    churn(0)

  be churn(n: USize) =>
    GU06Churn()
    if n < 300 then churn(n + 1) else _finish_part() end

  be holder_done(ok: Bool, detail: String) =>
    _holder_ok = ok
    _holder_detail = detail
    _finish_part()

  fun ref _finish_part() =>
    _pending = _pending - 1
    if _pending == 0 then
      _runner.done(_idx, _holder_ok, _holder_detail)
    end

primitive GU07Exp
  fun apply(): String val =>
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789abcdefghijklmnopqrstuvwxyz"

struct GU07S
  var s: String ref = String .> append(GU07Exp())

actor GU07Receiver
  var _held: ((NullablePointer[GU07S] val, U32) | None) = None

  new create() =>
    None

  be take(x: ((NullablePointer[GU07S] val, U32) | None)) =>
    _held = x

  be check(main: GU07Main) =>
    let code: I32 =
      match _held
      | (let p: NullablePointer[GU07S] val, _) =>
        try
          if p()?.s == GU07Exp() then 0 else 1 end
        else
          3
        end
      else
        2
      end
    main.finish(code)

actor GU07Main
  let _r: GU07Receiver = GU07Receiver
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    _r.take((recover val NullablePointer[GU07S](GU07S) end, U32(7)))
    churn(0)

  be churn(n: USize) =>
    var i: USize = 0
    while i < 2000 do
      let s = String(256)
      s.append("zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz")
      i = i + 1
    end
    if n < 200 then
      churn(n + 1)
    else
      _r.check(this)
    end

  be finish(code: I32) =>
    _runner.done(_idx, code == 0, "check_code=" + code.string())

primitive GU08Churn
  fun apply() =>
    var i: USize = 0
    while i < 2000 do
      let s = String(256)
      s.append("zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz")
      i = i + 1
    end

primitive GU08Exp
  fun apply(): String val =>
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789abcdefghijklmnopqrstuvwxyz"

// Distinct wrapper keeps this case's tuple type separate from other cases.
class val GU08Payload
  let text: String val
  new val create(text': String val) => text = text'

actor GU08Holder
  var _held: (((GU08Payload val, (USize | U8)), U32) | None) = None
  let _main: GU08Main

  new create(main: GU08Main) =>
    _main = main

  be take(v: (((GU08Payload val, (USize | U8)), U32) | None)) =>
    _held = v
    churn(0)

  be churn(n: USize) =>
    GU08Churn()
    if n < 200 then
      churn(n + 1)
    else
      match _held
      | ((let p: GU08Payload val, let k: (USize | U8)), let j: U32) =>
        _main.holder_done(p.text == GU08Exp(), "text corrupted")
      else
        _main.holder_done(false, "no match")
      end
    end

actor GU08Main
  let _runner: _Runner
  let _idx: USize
  var _pending: USize = 2
  var _holder_ok: Bool = false
  var _holder_detail: String = "holder not finished"

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    let payload: GU08Payload val =
      GU08Payload(recover val String .> append(GU08Exp()) end)
    let p: ((GU08Payload val, USize) | (GU08Payload val, U8)) =
      (payload, USize(1))
    let t: (((GU08Payload val, USize) | (GU08Payload val, U8)), U32) = (p, 7)
    let v: (((GU08Payload val, (USize | U8)), U32) | None) = t
    GU08Holder(this).take(v)
    churn(0)

  be churn(n: USize) =>
    GU08Churn()
    if n < 300 then churn(n + 1) else _finish_part() end

  be holder_done(ok: Bool, detail: String) =>
    _holder_ok = ok
    _holder_detail = detail
    _finish_part()

  fun ref _finish_part() =>
    _pending = _pending - 1
    if _pending == 0 then
      _runner.done(_idx, _holder_ok, _holder_detail)
    end

// Distinct class keeps this case's tuple type separate from other cases.
class val GU09Payload

struct GU09S
  var a: USize = 0x41414141
  var b: USize = 0x42424242

actor GU09Main
  // Unread on purpose: GC crashes if it reads a boxed-tuple descriptor from
  // struct GU09S.
  var _held: (((GU09Payload val, USize), U32) | (GU09S ref, U32) | None) = None
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    let t: (GU09S ref, U32) = (GU09S, 7)
    _held = t
    churn(0)

  be churn(n: USize) =>
    var i: USize = 0
    while i < 2000 do
      let s = String(256)
      s.append("zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz")
      i = i + 1
    end
    if n < 50 then churn(n + 1) else _runner.done(_idx, true, "ok") end
