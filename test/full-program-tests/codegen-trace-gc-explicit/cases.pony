use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

trait GE01T1
trait GE01T2
trait GE01U

class GE01Foo
  var n: U64 = 0

class GE01C is (GE01T1 & GE01U)
  var foo: GE01Foo = GE01Foo

actor GE01Writer
  let _c: GE01C ref

  new create(c: GE01C iso) =>
    _c = consume c

  be write(main: GE01Main, n: USize) =>
    var i: USize = 0
    while i < 1000 do
      _c.foo = GE01Foo
      i = i + 1
    end
    @pony_triggergc(@pony_ctx())
    if n > 0 then
      write(main, n - 1)
    else
      _after_gc(main)
    end

  be _after_gc(main: GE01Main) =>
    main.finish()

actor GE01Main
  // Unread on purpose: GE01Main must trace GE01C as GE01U tag while
  // GE01Writer mutates it.
  var _held: ((GE01T1 ref & GE01T2 ref) | GE01U tag | None) = None
  let _runner: _Runner
  let _idx: USize
  var _pending: USize = 2

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    let c: GE01C iso = recover iso GE01C end
    _held = c
    GE01Writer(consume c).write(this, 20)
    poll(20)

  be poll(n: USize) =>
    @pony_triggergc(@pony_ctx())
    if n > 0 then
      poll(n - 1)
    else
      _after_gc()
    end

  be _after_gc() =>
    _finish_part()

  be finish() =>
    _finish_part()

  fun ref _finish_part() =>
    _pending = _pending - 1
    if _pending == 0 then
      _runner.done(_idx, true, "ok")
    end

primitive GE02Local
primitive GE02Remote

class GE02A
  let text: String
  new create(n: U64) => text = recover val "payload-" + n.string() end

actor GE02Main
  let _held: Array[((GE02Local, GE02A ref) | (GE02Remote, GE02A tag))] =
    Array[((GE02Local, GE02A ref) | (GE02Remote, GE02A tag))]
  var _rounds: USize = 0
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    var i: U64 = 0
    while i < 500 do
      _held.push((GE02Local, GE02A(i)))
      i = i + 1
    end
    churn()

  be churn() =>
    let junk = Array[String]
    var i: U64 = 0
    while i < 20000 do
      junk.push(recover val "garbage-" + i.string() end)
      i = i + 1
    end
    @pony_triggergc(@pony_ctx())
    _rounds = _rounds + 1
    if _rounds < 5 then churn() else check() end

  be check() =>
    var good: USize = 0
    var i: U64 = 0
    for v in _held.values() do
      match v
      | (GE02Local, let a: GE02A box) =>
        if a.text == ("payload-" + i.string()) then good = good + 1 end
      end
      i = i + 1
    end
    _runner.done(_idx, good == 500, "good=" + good.string())

trait GE03T
  fun t(): U8

trait GE03U
  fun text(): String

class GE03B is GE03U
  let _text: String
  new create(n: USize) =>
    _text = recover val "payload-" + n.string() end
  fun text(): String => _text

actor GE03Receiver
  let _held: Array[(GE03T tag | GE03U iso)] = Array[(GE03T tag | GE03U iso)]
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx

  be take(x: (GE03T tag | GE03U iso)) =>
    _held.push(consume x)

  be sent(sender: GE03Sender) =>
    sender.churn(this)

  be check() =>
    var good: USize = 0
    var i: USize = _held.size()
    while i > 0 do
      i = i - 1
      try
        match _held.pop()?
        | let b: GE03B iso =>
          if b.text() == ("payload-" + i.string()) then good = good + 1 end
        end
      end
    end
    _runner.done(_idx, good == 500, "good=" + good.string())

actor GE03Sender
  var _rounds: USize = 0

  be send(r: GE03Receiver) =>
    var i: USize = 0
    while i < 500 do
      let u: GE03U iso = recover iso GE03B(i) end
      r.take(consume u)
      i = i + 1
    end
    r.sent(this)

  be churn(r: GE03Receiver) =>
    let junk = Array[String]
    var i: U64 = 0
    while i < 20000 do
      junk.push(recover val "garbage-" + i.string() end)
      i = i + 1
    end
    @pony_triggergc(@pony_ctx())
    _rounds = _rounds + 1
    if _rounds < 5 then churn(r) else _after_gc(r) end

  be _after_gc(r: GE03Receiver) =>
    r.check()

actor GE03Main
  new create(runner: _Runner, idx: USize) =>
    GE03Sender.send(GE03Receiver(runner, idx))

trait GE04T
  fun t(): U8

trait GE04U
  fun text(): String

class GE04B is GE04U
  let _text: String
  new val create(n: U64) =>
    _text = recover val "payload-" + n.string() end
  fun text(): String => _text

actor GE04Receiver
  let _held: Array[(GE04T tag | GE04U val)] = Array[(GE04T tag | GE04U val)]
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx

  be take(x: (GE04T tag | GE04U val)) =>
    _held.push(x)

  be sent(sender: GE04Sender) =>
    sender.churn(this)

  be check() =>
    var good: USize = 0
    var i: U64 = 0
    for h in _held.values() do
      match h
      | let u: GE04B val =>
        if u.text() == ("payload-" + i.string()) then good = good + 1 end
      end
      i = i + 1
    end
    _runner.done(_idx, good == 500, "good=" + good.string())

actor GE04Sender
  var _rounds: USize = 0

  be send(r: GE04Receiver) =>
    var i: U64 = 0
    while i < 500 do
      let u: GE04U val = GE04B(i)
      r.take(u)
      i = i + 1
    end
    r.sent(this)

  be churn(r: GE04Receiver) =>
    let junk = Array[String]
    var i: U64 = 0
    while i < 20000 do
      junk.push(recover val "garbage-" + i.string() end)
      i = i + 1
    end
    @pony_triggergc(@pony_ctx())
    _rounds = _rounds + 1
    if _rounds < 5 then churn(r) else _after_gc(r) end

  be _after_gc(r: GE04Receiver) =>
    r.check()

actor GE04Main
  new create(runner: _Runner, idx: USize) =>
    GE04Sender.send(GE04Receiver(runner, idx))

trait GE05T
trait GE05U

class GE05B is GE05U
  let text: String
  new val create(n: U64) =>
    text = recover val "payload-" + n.string() end

actor GE05Receiver
  let _held: Array[GE05B val] = Array[GE05B val]
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx

  be take(x: (GE05T tag | GE05U iso | GE05U val | None)) =>
    match consume x
    | let b: GE05B val => _held.push(b)
    end

  be check() =>
    var good: USize = 0
    var i: U64 = 0
    for b in _held.values() do
      if b.text == ("payload-" + i.string()) then good = good + 1 end
      i = i + 1
    end
    _runner.done(_idx, good == 500, "good=" + good.string())

actor GE05Main
  let _r: GE05Receiver
  var _rounds: USize = 0

  new create(runner: _Runner, idx: USize) =>
    _r = GE05Receiver(runner, idx)
    var i: U64 = 0
    while i < 500 do
      _r.take(GE05B(i))
      i = i + 1
    end
    churn()

  be churn() =>
    let junk = Array[String]
    var i: U64 = 0
    while i < 20000 do
      junk.push(recover val "garbage-" + i.string() end)
      i = i + 1
    end
    @pony_triggergc(@pony_ctx())
    _rounds = _rounds + 1
    if _rounds < 5 then churn() else _after_gc() end

  be _after_gc() =>
    _r.check()

class GE06Foo
  let text: String
  new val create(n: U64) =>
    text = recover val "foo-" + n.string() end

class GE06Bar
  let text: String
  new iso create(n: U64) =>
    text = recover val "bar-" + n.string() end

class GE06Baz

actor GE06Qux

type GE06Msg is
  (U64 | U32 | None | GE06Foo val | GE06Bar iso | GE06Baz tag | GE06Qux)

actor GE06Receiver
  let _held: Array[(U64 | U32 | None | GE06Foo val | GE06Baz tag | GE06Qux)] =
    Array[(U64 | U32 | None | GE06Foo val | GE06Baz tag | GE06Qux)]
  let _bars: Array[GE06Bar] = Array[GE06Bar]
  var _rounds: USize = 0
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx

  be take(x: GE06Msg) =>
    match consume x
    | let b: GE06Bar iso => _bars.push(consume b)
    | let other: (U64 | U32 | None | GE06Foo val | GE06Baz tag | GE06Qux) =>
      _held.push(other)
    end

  be sent(sender: GE06Sender) =>
    churn(sender)

  be churn(sender: GE06Sender) =>
    let junk = Array[String]
    var i: U64 = 0
    while i < 20000 do
      junk.push(recover val "garbage-" + i.string() end)
      i = i + 1
    end
    @pony_triggergc(@pony_ctx())
    _rounds = _rounds + 1
    if _rounds < 5 then churn(sender) else sender.churn(this) end

  be check() =>
    var u64s: U64 = 0
    var u32s: U32 = 0
    var nones: USize = 0
    var foos: USize = 0
    var tags: USize = 0
    var actors: USize = 0

    for h in _held.values() do
      match h
      | let u: U64 => u64s = u64s + u
      | let u: U32 => u32s = u32s + u
      | None => nones = nones + 1
      | let f: GE06Foo val => if f.text.at("foo-") then foos = foos + 1 end
      | let z: GE06Baz tag => tags = tags + 1
      | let q: GE06Qux => actors = actors + 1
      end
    end

    var bars: USize = 0
    for b in _bars.values() do
      if b.text.at("bar-") then bars = bars + 1 end
    end

    let good = (u64s == 4950) and (u32s == 4950) and (nones == 100) and
      (foos == 100) and (tags == 100) and (actors == 100) and (bars == 100)
    _runner.done(
      _idx, good,
      "u64s=" + u64s.string() + " u32s=" + u32s.string() +
      " nones=" + nones.string() + " foos=" + foos.string() +
      " tags=" + tags.string() + " actors=" + actors.string() +
      " bars=" + bars.string())

actor GE06Sender
  var _rounds: USize = 0

  be send(r: GE06Receiver) =>
    var i: U64 = 0
    while i < 100 do
      r.take(i)
      r.take(i.u32())
      r.take(None)
      r.take(GE06Foo(i))
      r.take(GE06Bar(i))
      r.take(GE06Baz)
      r.take(GE06Qux)
      i = i + 1
    end
    r.sent(this)

  be churn(r: GE06Receiver) =>
    let junk = Array[String]
    var i: U64 = 0
    while i < 20000 do
      junk.push(recover val "garbage-" + i.string() end)
      i = i + 1
    end
    @pony_triggergc(@pony_ctx())
    _rounds = _rounds + 1
    if _rounds < 5 then churn(r) else _after_gc(r) end

  be _after_gc(r: GE06Receiver) =>
    r.check()

actor GE06Main
  new create(runner: _Runner, idx: USize) =>
    GE06Sender.send(GE06Receiver(runner, idx))

trait GE07T
  fun t(): U8

trait GE07U
  fun text(): String

class GE07B is GE07U
  let _text: String
  new val create(n: U64) =>
    _text = recover val "payload-" + n.string() end
  fun text(): String => _text

actor GE07Receiver
  let _held: Array[(GE07T tag | GE07U val | None)] =
    Array[(GE07T tag | GE07U val | None)]
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx

  be take(x: (GE07T tag | GE07U val | None)) =>
    _held.push(x)

  be sent(sender: GE07Sender) =>
    sender.churn(this)

  be check() =>
    var good: USize = 0
    var i: U64 = 0
    for h in _held.values() do
      match h
      | let u: GE07B val =>
        if u.text() == ("payload-" + i.string()) then good = good + 1 end
      end
      i = i + 1
    end
    _runner.done(_idx, good == 500, "good=" + good.string())

actor GE07Sender
  var _rounds: USize = 0

  be send(r: GE07Receiver) =>
    var i: U64 = 0
    while i < 500 do
      let u: (GE07U val | None) = GE07B(i)
      r.take(u)
      i = i + 1
    end
    r.sent(this)

  be churn(r: GE07Receiver) =>
    let junk = Array[String]
    var i: U64 = 0
    while i < 20000 do
      junk.push(recover val "garbage-" + i.string() end)
      i = i + 1
    end
    @pony_triggergc(@pony_ctx())
    _rounds = _rounds + 1
    if _rounds < 5 then churn(r) else _after_gc(r) end

  be _after_gc(r: GE07Receiver) =>
    r.check()

actor GE07Main
  new create(runner: _Runner, idx: USize) =>
    GE07Sender.send(GE07Receiver(runner, idx))

class GE08Foo
  var x: U64 = 0

class GE08Bar

actor GE08Main
  var _held: (U32 | GE08Foo ref | GE08Bar val) = U32(7)
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    next(20)

  be next(n: USize) =>
    @pony_triggergc(@pony_ctx())
    if n > 0 then
      next(n - 1)
    else
      _check()
    end

  be _check() =>
    match _held
    | let u: U32 => _runner.done(_idx, u == 7, "u=" + u.string())
    else
      _runner.done(_idx, false, "no match")
    end

class GE09X
  let s: String
  new iso create(i: USize) => s = "payload " + i.string()

trait GE09S[T: #any*]

class GE09K is GE09S[GE09X iso]
  let x: GE09X
  new create(x': GE09X iso) => x = consume x'

trait GE09A
  fun a()

trait GE09HasB
  fun b()

class GE09B is GE09HasB
  fun b() => None

type GE09Held is ((GE09A val, GE09S[GE09X iso] tag) | (GE09HasB val, GE09K val))

actor GE09Sink
  let _ks: Array[GE09K val] = []
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx

  be take(h: GE09Held) =>
    match h
    | (let b: GE09B val, let k: GE09K val) => _ks.push(k)
    end

  be collect() =>
    @pony_triggergc(@pony_ctx())
    check()

  be check() =>
    var good: USize = 0
    for (i, k) in _ks.pairs() do
      if k.x.s == ("payload " + i.string()) then good = good + 1 end
    end
    _runner.done(_idx, good == 20_000, "good=" + good.string())

actor GE09Main
  new create(runner: _Runner, idx: USize) =>
    let sink = GE09Sink(runner, idx)
    let b: GE09B val = recover val GE09B end
    var i: USize = 0
    while i < 20_000 do
      sink.take((b, recover val GE09K(GE09X(i)) end))
      i = i + 1
    end
    sink.collect()

class GE10X

trait GE10T

trait GE10U[A: #any*]
  fun text(): String box

class GE10C[A: #any*] is GE10U[A]
  let s: String
  new create(i: USize) => s = GE10Text(i)
  fun text(): String box => s

primitive GE10Text
  fun apply(i: USize): String =>
    recover String .> append("text ") .> append(i.string()) end

class GE10Holder[A: #any*]
  let c: (GE10T tag | GE10U[A] box)
  new create(c': (GE10T tag | GE10U[A] box)) => c = c'

actor GE10Keeper[A: #any*]
  let _kept: Array[(GE10T tag | GE10U[A] val)] = _kept.create()

  be keep(c: (GE10T tag | GE10U[A] val)) => _kept.push(c)
  be collect() => @pony_triggergc(@pony_ctx())

  be check(
    main: GE10Main,
    is_c: {((GE10T tag | GE10U[A] val), USize): Bool} val)
  =>
    var ok = _kept.size() == 100
    for (i, c) in _kept.pairs() do
      if not is_c(c, i) then ok = false end
    end
    main.kept(ok)

class GE10First
  var h: (GE10Holder[GE10X iso] | None) = None
  var a: (Array[(GE10T tag | GE10U[GE10X iso] box)] | None) = None
  var k: (GE10Keeper[GE10X iso] | None) = None

actor GE10Main
  // Do not reorder: the reach pass must visit _first before _holders, _array,
  // and _keeper.
  let _first: GE10First = GE10First
  let _holders: Array[GE10Holder[GE10X iso^]] = _holders.create()
  let _array: Array[(GE10T tag | GE10U[GE10X iso^] box)] = _array.create()
  let _keeper: GE10Keeper[GE10X iso^] = GE10Keeper[GE10X iso^]
  var _wrong: I32 = 0
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    var i: USize = 0
    while i < 100 do
      _holders.push(GE10Holder[GE10X iso^](GE10C[GE10X iso^](i)))
      _array.push(GE10C[GE10X iso^](i))
      _keeper.keep(recover GE10C[GE10X iso^](i) end)
      i = i + 1
    end
    next(3)

  be next(n: USize) =>
    @pony_triggergc(@pony_ctx())
    _keeper.collect()
    if n > 0 then next(n - 1) else finish() end

  be finish() =>
    let other = Array[String]
    var i: USize = 0
    while i < 4000 do
      other.push(recover String .> append("another text") end)
      i = i + 1
    end

    for (j, h) in _holders.pairs() do
      if not is_c(h.c, j) then _wrong = _wrong or 1 end
    end
    for (j, c) in _array.pairs() do
      if not is_c(c, j) then _wrong = _wrong or 2 end
    end

    _keeper.check(
      this,
      {(c: (GE10T tag | GE10U[GE10X iso^] val), i: USize): Bool =>
        match c
        | let c': GE10C[GE10X iso^] val => c'.s == GE10Text(i)
        else
          false
        end
      })

  be kept(ok: Bool) =>
    if not ok then _wrong = _wrong or 4 end
    _runner.done(_idx, _wrong == 0, "wrong_mask=" + _wrong.string())

  fun is_c(c: (GE10T tag | GE10U[GE10X iso^] box), i: USize): Bool =>
    match c
    | let c': GE10C[GE10X iso^] box => c'.s == GE10Text(i)
    else
      false
    end

trait GE11T

trait GE11U[A: #any*]
  fun text(): String box

class GE11C[A: #any*] is GE11U[A]
  var s: String ref = String
  fun text(): String box => s

class GE11First
  var c: (GE11C[String iso] tag | None) = None

actor GE11Main
  // Do not reorder: the reach pass must visit _first before _alone and
  // _in_union.
  let _first: GE11First = GE11First
  let _alone: Array[GE11U[String iso^] box] = _alone.create()
  let _in_union: Array[(GE11T tag | GE11U[String iso^] box)] =
    _in_union.create()
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    var i: USize = 0
    while i < 100 do
      _alone.push(make(i))
      _in_union.push(make(i))
      i = i + 1
    end
    next(3)

  fun make(i: USize): GE11C[String iso^] ref =>
    let c: GE11C[String iso^] ref = GE11C[String iso^]
    c.s .> append("text ") .> append(i.string())
    c

  be next(n: USize) =>
    @pony_triggergc(@pony_ctx())
    if n > 0 then next(n - 1) else finish() end

  be finish() =>
    let other = Array[String ref]
    var i: USize = 0
    while i < 2000 do
      other.push(String .> append("another text"))
      i = i + 1
    end

    var wrong: I32 = 0
    for (j, c) in _alone.pairs() do
      if not is_text(c, j) then wrong = wrong or 1 end
    end
    for (j, c) in _in_union.pairs() do
      match c
      | let c': GE11C[String iso^] box =>
        if not is_text(c', j) then wrong = wrong or 2 end
      else
        wrong = wrong or 2
      end
    end
    _runner.done(_idx, wrong == 0, "wrong_mask=" + wrong.string())

  fun is_text(c: GE11U[String iso^] box, i: USize): Bool =>
    c.text() == ("text " + i.string())

trait GE12T
trait GE12U

class GE12C is (GE12T & GE12U)
  var s: Array[U8] iso = recover Array[U8] end

actor GE12B
  be take(x: (GE12T iso! | GE12U val)) =>
    @pony_triggergc(@pony_ctx())

  be sync(main: GE12Main) =>
    main.part_done()

actor GE12D
  var _c: (GE12C iso | None) = None
  let _main: GE12Main

  new create(main: GE12Main) =>
    _main = main

  be take(c: GE12C iso) =>
    _c = consume c
    @pony_triggergc(@pony_ctx())
    drop()

  be drop() =>
    _c = None
    @pony_triggergc(@pony_ctx())
    finish()

  be finish() =>
    @pony_triggergc(@pony_ctx())
    _after_gc()

  be _after_gc() =>
    _main.part_done()

actor GE12Main
  let _runner: _Runner
  let _idx: USize
  var _pending: USize = 3

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    let c: GE12C iso = GE12C
    let b = GE12B
    b.take(c)
    b.sync(this)
    c.s = recover Array[U8] .> push(1) end
    GE12D(this).take(consume c)
    tick(0)

  be tick(n: USize) =>
    @pony_triggergc(@pony_ctx())
    if n < 50 then tick(n + 1) else _after_gc() end

  be _after_gc() =>
    _finish_part()

  be part_done() =>
    _finish_part()

  fun ref _finish_part() =>
    _pending = _pending - 1
    if _pending == 0 then
      _runner.done(_idx, true, "ok")
    end

trait GE13T
trait GE13U

class GE13C is (GE13T & GE13U)
  var s: Array[U8] iso = recover Array[U8] end

actor GE13B
  // Do not reorder: this case tests tracing an iso alias when val comes
  // before iso! in the parameter union.
  be take(x: (GE13U val | GE13T iso!)) =>
    @pony_triggergc(@pony_ctx())

  be sync(main: GE13Main) =>
    main.part_done()

actor GE13D
  var _c: (GE13C iso | None) = None
  let _main: GE13Main

  new create(main: GE13Main) =>
    _main = main

  be take(c: GE13C iso) =>
    _c = consume c
    @pony_triggergc(@pony_ctx())
    drop()

  be drop() =>
    _c = None
    @pony_triggergc(@pony_ctx())
    finish()

  be finish() =>
    @pony_triggergc(@pony_ctx())
    _after_gc()

  be _after_gc() =>
    _main.part_done()

actor GE13Main
  let _runner: _Runner
  let _idx: USize
  var _pending: USize = 3

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    let c: GE13C iso = GE13C
    let b = GE13B
    b.take(c)
    b.sync(this)
    c.s = recover Array[U8] .> push(1) end
    GE13D(this).take(consume c)
    tick(0)

  be tick(n: USize) =>
    @pony_triggergc(@pony_ctx())
    if n < 50 then tick(n + 1) else _after_gc() end

  be _after_gc() =>
    _finish_part()

  be part_done() =>
    _finish_part()

  fun ref _finish_part() =>
    _pending = _pending - 1
    if _pending == 0 then
      _runner.done(_idx, true, "ok")
    end

struct GE14S[A]
  let text: String
  new create(n: U64) => text = recover val "payload-" + n.string() end

class GE14Make[A]
  fun apply(n: U64): GE14S[A!] ref => GE14S[A!](n)

type GE14Held is ((GE14S[String box] ref, U8) | None)

actor GE14Main
  let _held: Array[GE14Held] = Array[GE14Held]
  var _rounds: USize = 0
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    // Use GE14S[String trn] first and last so reach order does not matter.
    GE14S[String trn](0)
    var i: U64 = 0
    while i < 500 do
      let made = GE14Make[String trn](i)
      _held.push((made, U8(1)))
      i = i + 1
    end
    churn()
    GE14S[String trn](0)

  be churn() =>
    let junk = Array[String]
    var i: U64 = 0
    while i < 20000 do
      junk.push(recover val "garbage-" + i.string() end)
      i = i + 1
    end
    @pony_triggergc(@pony_ctx())
    _rounds = _rounds + 1
    if _rounds < 5 then churn() else check() end

  be check() =>
    var good: USize = 0
    var i: U64 = 0
    for h in _held.values() do
      match h
      | (let s: GE14S[String box] ref, _) =>
        if s.text == ("payload-" + i.string()) then good = good + 1 end
      end
      i = i + 1
    end
    _runner.done(_idx, good == 500, "good=" + good.string())

struct GE15S[A]
  let text: String
  new create(n: U64) => text = recover val "payload-" + n.string() end

class GE15Make[A]
  fun apply(n: U64): GE15S[A!] ref => GE15S[A!](n)

type GE15Held is ((GE15S[String tag] ref, U8) | None)

actor GE15Main
  let _held: Array[GE15Held] = Array[GE15Held]
  var _rounds: USize = 0
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    // Use GE15S[String iso] first and last so reach order does not matter.
    GE15S[String iso](0)
    var i: U64 = 0
    while i < 500 do
      let made = GE15Make[String iso](i)
      _held.push((made, U8(1)))
      i = i + 1
    end
    churn()
    GE15S[String iso](0)

  be churn() =>
    let junk = Array[String]
    var i: U64 = 0
    while i < 20000 do
      junk.push(recover val "garbage-" + i.string() end)
      i = i + 1
    end
    @pony_triggergc(@pony_ctx())
    _rounds = _rounds + 1
    if _rounds < 5 then churn() else check() end

  be check() =>
    var good: USize = 0
    var i: U64 = 0
    for h in _held.values() do
      match h
      | (let s: GE15S[String tag] ref, _) =>
        if s.text == ("payload-" + i.string()) then good = good + 1 end
      end
      i = i + 1
    end
    _runner.done(_idx, good == 500, "good=" + good.string())
