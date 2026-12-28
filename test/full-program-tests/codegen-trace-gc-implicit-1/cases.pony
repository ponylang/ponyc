use @memcmp[I32](a: Pointer[U8] tag, b: Pointer[U8] tag, n: USize)

trait GI01T1
trait GI01T2

class GI01Both is (GI01T1 & GI01T2)
  let text: String ref

  new create(text': String) =>
    text = String .> append(text')

class GI01OnlyT1 is GI01T1

actor GI01Main
  let _expected: String val =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789abcdefghijklmnopqrstuvwxyz"
  var _held: ((GI01T1 ref & GI01T2 ref) | Array[U8] val)
  // Keep GI01OnlyT1 reachable as a GI01T1 that does not provide GI01T2.
  let _other: GI01T1 = GI01OnlyT1
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    _held = GI01Both(_expected)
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
      match _held
      | let b: GI01Both =>
        _runner.done(_idx, b.text == _expected, "text corrupted")
      else
        _runner.done(_idx, false, "no match")
      end
    end

class GI02X
type GI02A0 is (GI02X iso, None)
type GI02E0 is (GI02X iso^, None)
type GI02A1 is (GI02A0, None)
type GI02E1 is (GI02E0, None)
type GI02A2 is (GI02A1, None)
type GI02E2 is (GI02E1, None)

trait GI02T2[A, B: #any*]
trait GI02T1[A, B: #any*] is GI02T2[A, B]

class GI02One is GI02T1[GI02A2, GI02A2]

class GI02Two is GI02T1[GI02A2, GI02E2]
  let s: String
  new create(i: USize) => s = GI02Text(i)

primitive GI02Text
  fun apply(i: USize): String =>
    recover String .> append("made at ") .> append(i.string()) end

class GI02Keep[A, B: #any*]
  var tuple: ((U8, GI02T2[A, B]) | (U16, None)) = (U16(1), None)
  var plain: (GI02T2[A, B] | String val | None) = None

  new create() => None
  fun ref set_tuple(x: GI02T1[A, B]) => tuple = (U8(1), x)
  fun ref set_plain(x: GI02T1[A, B]) => plain = x

  fun hit_tuple(i: USize): Bool =>
    match tuple
    | (let _: U8, let two: GI02Two box) => two.s == GI02Text(i)
    else
      false
    end

  fun hit_plain(i: USize): Bool =>
    match plain
    | let two: GI02Two box => two.s == GI02Text(i)
    else
      false
    end

actor GI02Main
  // Do not reorder: the reach pass must visit _first before _holds.
  let _first: GI02Keep[GI02A2, GI02A2] = GI02Keep[GI02A2, GI02A2]
  let _holds: Array[GI02Keep[GI02A2, GI02E2]] = _holds.create()
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    _first.set_tuple(GI02One)
    _first.set_plain(GI02One)
    _first.hit_tuple(0)
    _first.hit_plain(0)
    var i: USize = 0
    while i < 100 do
      let k = GI02Keep[GI02A2, GI02E2]
      k.set_tuple(GI02Two(i))
      k.set_plain(GI02Two(i))
      _holds.push(k)
      i = i + 1
    end
    churn(20)

  be churn(n: USize) =>
    let junk = Array[String]
    var i: USize = 0
    while i < 20000 do
      junk.push(recover String .> append("junk in ") .> append(i.string()) end)
      i = i + 1
    end
    if n > 0 then churn(n - 1) else check() end

  fun check() =>
    var tuples: USize = 0
    var plains: USize = 0
    for (i, hold) in _holds.pairs() do
      if hold.hit_tuple(i) then tuples = tuples + 1 end
      if hold.hit_plain(i) then plains = plains + 1 end
    end
    _runner.done(
      _idx, (tuples == 100) and (plains == 100),
      "tuples=" + tuples.string() + " plains=" + plains.string())

class GI03X

trait GI03T2[A, B: #any*]
trait GI03T1[A, B: #any*] is GI03T2[A, B]

class GI03One is GI03T1[GI03X iso, GI03X iso]

class GI03Two is GI03T1[GI03X iso, GI03X iso^]
  let s: String
  new create(i: USize) => s = GI03Text(i)

primitive GI03Text
  fun apply(i: USize): String =>
    recover String .> append("made at ") .> append(i.string()) end

class GI03Keep[A, B: #any*]
  var tuple: ((U8, GI03T2[A, B]) | (U16, None)) = (U16(1), None)
  var plain: (GI03T2[A, B] | String val | None) = None

  new create() => None
  fun ref set_tuple(x: GI03T1[A, B]) => tuple = (U8(1), x)
  fun ref set_plain(x: GI03T1[A, B]) => plain = x

  fun hit_tuple(i: USize): Bool =>
    match tuple
    | (let _: U8, let two: GI03Two box) => two.s == GI03Text(i)
    else
      false
    end

  fun hit_plain(i: USize): Bool =>
    match plain
    | let two: GI03Two box => two.s == GI03Text(i)
    else
      false
    end

actor GI03Main
  // Do not reorder: the reach pass must visit _first before _holds.
  let _first: GI03Keep[GI03X iso, GI03X iso] = GI03Keep[GI03X iso, GI03X iso]
  let _holds: Array[GI03Keep[GI03X iso, GI03X iso^]] = _holds.create()
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    _first.set_tuple(GI03One)
    _first.set_plain(GI03One)
    _first.hit_tuple(0)
    _first.hit_plain(0)
    var i: USize = 0
    while i < 100 do
      let k = GI03Keep[GI03X iso, GI03X iso^]
      k.set_tuple(GI03Two(i))
      k.set_plain(GI03Two(i))
      _holds.push(k)
      i = i + 1
    end
    churn(20)

  be churn(n: USize) =>
    let junk = Array[String]
    var i: USize = 0
    while i < 20000 do
      junk.push(recover String .> append("junk in ") .> append(i.string()) end)
      i = i + 1
    end
    if n > 0 then churn(n - 1) else check() end

  fun check() =>
    var tuples: USize = 0
    var plains: USize = 0
    for (i, hold) in _holds.pairs() do
      if hold.hit_tuple(i) then tuples = tuples + 1 end
      if hold.hit_plain(i) then plains = plains + 1 end
    end
    _runner.done(
      _idx, (tuples == 100) and (plains == 100),
      "tuples=" + tuples.string() + " plains=" + plains.string())

trait GI04T1
trait GI04T2

// Distinct wrapper keeps this case's tuple type separate from other cases.
class val GI04Payload
  let text: String val
  new val create(text': String val) => text = text'

actor GI04Main
  let _expected: String val =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789abcdefghijklmnopqrstuvwxyz"
  var _held:
    ((((GI04Payload val, USize) | (GI04T1 val & GI04T2 val)), U32) | None)
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    let p: GI04Payload val =
      GI04Payload(recover val String .> append(_expected) end)
    let t: ((GI04Payload val, USize), U32) = ((p, 1), 7)
    _held = t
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
      match _held
      | ((let p: GI04Payload val, let k: USize), let j: U32) =>
        _runner.done(_idx, p.text == _expected, "text corrupted")
      else
        _runner.done(_idx, false, "no match")
      end
    end

// Distinct wrapper keeps this case's tuple type separate from other cases.
class val GI05Payload
  let text: String val
  new val create(text': String val) => text = text'

type GI05P is (GI05Payload val, USize)

actor GI05Main
  let _expected: String val =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789abcdefghijklmnopqrstuvwxyz"
  var _held: (((GI05P | None), U32) | None)
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    let p: GI05Payload val =
      GI05Payload(recover val String .> append(_expected) end)
    let t: (GI05P, U32) = ((p, 1), 7)
    _held = t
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
      match _held
      | ((let p: GI05Payload val, let k: USize), let j: U32) =>
        _runner.done(_idx, p.text == _expected, "text corrupted")
      else
        _runner.done(_idx, false, "no match")
      end
    end

// Distinct wrapper keeps this case's tuple type separate from other cases.
class val GI06Payload
  let text: String val
  new val create(text': String val) => text = text'

actor GI06Main
  let _expected: String val =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789abcdefghijklmnopqrstuvwxyz"
  var _held: ((((GI06Payload val, USize) | None), U32) | None)
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    let p: GI06Payload val =
      GI06Payload(recover val String .> append(_expected) end)
    let t: ((GI06Payload val, USize), U32) = ((p, 1), 7)
    _held = t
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
      match _held
      | ((let p: GI06Payload val, let k: USize), let j: U32) =>
        _runner.done(_idx, p.text == _expected, "text corrupted")
      else
        _runner.done(_idx, false, "no match")
      end
    end

primitive GI07Exp
  fun apply(): String val =>
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789abcdefghijklmnopqrstuvwxyz"

struct GI07S
  var s: String ref = String .> append(GI07Exp())

struct GI07G[A]
  var s: String ref = String .> append(GI07Exp())

type GI07NP is NullablePointer[GI07S]

actor GI07Main
  var _plain: ((NullablePointer[GI07S] ref, U32) | None) = None
  var _second: ((U32, NullablePointer[GI07S] ref) | None) = None
  var _nested: (((NullablePointer[GI07S] ref, U32), U32) | None) = None
  var _alias: ((GI07NP, U32) | None) = None
  var _element: ((((NullablePointer[GI07S] ref, U32) | None), U32) | None) =
    None
  // Do not normalize union order: GI07G[(String val | None)] here and
  // GI07G[(None | String val)] in create produce separate descriptors.
  var _reordered:
    ((NullablePointer[GI07G[(String val | None)]] ref, U32) | None) = None
  var _none: ((NullablePointer[GI07S] ref, U32) | None) = None
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    _plain = (NullablePointer[GI07S](GI07S), U32(7))
    _second = (U32(7), NullablePointer[GI07S](GI07S))
    _nested = ((NullablePointer[GI07S](GI07S), U32(7)), U32(8))
    _alias = (GI07NP(GI07S), U32(7))
    _element = ((NullablePointer[GI07S](GI07S), U32(7)), U32(8))
    let g: (NullablePointer[GI07G[(None | String val)]] ref, U32) =
      (NullablePointer[GI07G[(None | String val)]](GI07G[(None | String val)]),
      7)
    _reordered = g
    _none = (NullablePointer[GI07S].none(), U32(7))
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
      let code = check()
      _runner.done(_idx, code == 0, "check_code=" + code.string())
    end

  fun ref check(): I32 =>
    match _plain
    | (let p: NullablePointer[GI07S] ref, _) =>
      if not intact(p) then return 1 end
    else
      return 2
    end

    match _second
    | (_, let p: NullablePointer[GI07S] ref) =>
      if not intact(p) then return 3 end
    else
      return 4
    end

    match _nested
    | ((let p: NullablePointer[GI07S] ref, _), _) =>
      if not intact(p) then return 5 end
    else
      return 6
    end

    match _alias
    | (let p: GI07NP, _) => if not intact(p) then return 7 end
    else
      return 8
    end

    match _element
    | ((let p: NullablePointer[GI07S] ref, _), _) =>
      if not intact(p) then return 9 end
    else
      return 10
    end

    match _reordered
    | (let p: NullablePointer[GI07G[(String val | None)]] ref, _) =>
      try
        if p()?.s != GI07Exp() then return 11 end
      else
        return 11
      end
    else
      return 12
    end

    match _none
    | (let p: NullablePointer[GI07S] ref, _) =>
      if not p.is_none() then return 13 end
    else
      return 14
    end

    0

  fun intact(p: NullablePointer[GI07S] box): Bool =>
    try
      p()?.s == GI07Exp()
    else
      false
    end

primitive GI08Exp
  fun apply(): String val =>
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789abcdefghijklmnopqrstuvwxyz"

struct GI08S
  var s: String ref = String .> append(GI08Exp())

struct GI08G[A]
  var s: String ref = String .> append(GI08Exp())

struct GI08T
  var n: USize = 0x41414141
  var s: String ref = String .> append(GI08Exp())

actor GI08Main
  var _struct: ((GI08S ref, U32) | None) = None
  var _pointer: ((Pointer[U8] tag, U32) | None) = None
  // Unread on purpose: GC crashes if it traces GI08T as GI08S.
  var _two: ((GI08S ref, U32) | (GI08T ref, U32) | None) = None
  // Do not normalize union order: GI08G[(String val | None)] here and
  // GI08G[(None | String val)] in create produce separate descriptors.
  var _reordered: ((GI08G[(String val | None)] ref, U32) | None) = None
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    let s: (GI08S ref, U32) = (GI08S, 7)
    _struct = s
    let str = String(256) .> append(GI08Exp())
    let p: (Pointer[U8] tag, U32) = (str.cpointer(), 7)
    _pointer = p
    let t: (GI08T ref, U32) = (GI08T, 7)
    _two = t
    let g: (GI08G[(None | String val)] ref, U32) =
      (GI08G[(None | String val)], 7)
    _reordered = g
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
      let code = check()
      _runner.done(_idx, code == 0, "check_code=" + code.string())
    end

  fun ref check(): I32 =>
    let e = GI08Exp()
    match _struct
    | (let s: GI08S ref, _) => if s.s != e then return 1 end
    else
      return 2
    end

    match _pointer
    | (let p: Pointer[U8] tag, _) =>
      if @memcmp(p, e.cpointer(), e.size()) != 0 then return 3 end
    else
      return 4
    end

    match _reordered
    | (let g: GI08G[(String val | None)] ref, _) =>
      if g.s != e then return 5 end
    else
      return 6
    end

    0

class GI09X
class GI09Y

primitive GI09Exp
  fun apply(): String val =>
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789abcdefghijklmnopqrstuvwxyz"

struct GI09S[A: #any*]
  var s: String ref = String .> append(GI09Exp())

actor GI09Main
  // Do not normalize union order: GI09S[(GI09X iso | GI09Y iso)] here and
  // GI09S[(GI09Y iso | GI09X iso)] in create produce separate descriptors.
  var _held: ((GI09S[(GI09X iso | GI09Y iso)] ref, U32) | None) = None
  // Keep GI09S[(GI09Y iso^ | GI09X iso^)] reachable alongside the
  // non-ephemeral types.
  let _ephemeral_size: USize
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    let s: (GI09S[(GI09Y iso | GI09X iso)] ref, U32) =
      (GI09S[(GI09Y iso | GI09X iso)], 7)
    _held = s
    _ephemeral_size = Array[GI09S[(GI09Y iso^ | GI09X iso^)]].size()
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
      match _held
      | (let s: GI09S[(GI09X iso | GI09Y iso)] ref, _) =>
        let kept = s.s == GI09Exp()
        _runner.done(
          _idx, (_ephemeral_size == 0) and kept,
          "size=" + _ephemeral_size.string() + " kept=" + kept.string())
      else
        _runner.done(_idx, false, "no match")
      end
    end

// Distinct class keeps this case's tuple type separate from other cases.
class val GI10Payload

actor GI10Main
  var _held: ((((GI10Payload val, USize) | U32), U8) | None) = None
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    let e: ((GI10Payload val, USize) | U32) = U32(0x12345678)
    let t: (((GI10Payload val, USize) | U32), U8) = (e, 7)
    _held = t
    churn(0)

  be churn(n: USize) =>
    var i: USize = 0
    while i < 2000 do
      let s = String(256)
      s.append("zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz")
      i = i + 1
    end
    if n < 50 then
      churn(n + 1)
    else
      match _held
      | (let x: U32, let k: U8) =>
        _runner.done(_idx, x == 0x12345678, "x=" + x.string())
      else
        _runner.done(_idx, false, "no match")
      end
    end
