use @pony_ctx[Pointer[None]]()
use @pony_triggergc[None](ctx: Pointer[None])

// EM01 (embed-gc-acquire-embedded-struct-forward): Forwarder reaches an
// embedded struct through a val object, acquires it from the owner, and passes
// it to Keeper. The owner's next collection must not crash.
struct EM01S
  var x: U64 = 5
  new create() => None

class EM01O
  embed s: EM01S = EM01S

actor EM01Keeper
  var _s: EM01S val = recover EM01S end
  be take(s: EM01S val, main: EM01Main) =>
    _s = s
    main.keeper_done()

actor EM01Forwarder
  var _o: (EM01O val | None) = None
  be take(o: EM01O val, main: EM01Main) =>
    _o = o
    EM01Keeper.take(o.s, main)
    main.collect()

actor EM01Main
  var _o: (EM01O val | None) = None
  let _runner: _Runner
  var _pending: USize = 2

  new create(runner: _Runner) =>
    _runner = runner
    let o: EM01O val = recover EM01O end
    _o = o
    EM01Forwarder.take(o, this)

  be collect() =>
    @pony_triggergc(@pony_ctx())
    check()

  be check() =>
    _part_done()

  be keeper_done() =>
    _part_done()

  fun ref _part_done() =>
    _pending = _pending - 1
    if _pending == 0 then
      _runner.done(0, true)
    end

// EM02 (embed-gc-acquire-embedded-struct-hold): Holder acquires an embedded
// struct through a val object, keeps it, and collects. Owner's next collection
// must not crash.
struct EM02S
  var x: U64 = 5
  new create() => None

class EM02O
  embed s: EM02S = EM02S

actor EM02Holder
  var _o: (EM02O val | None) = None
  var _s: EM02S val = recover EM02S end
  be take(o: EM02O val, main: EM02Main) =>
    _o = o
    _s = o.s
    @pony_triggergc(@pony_ctx())
    step(main)
  be step(main: EM02Main) =>
    main.collect()

actor EM02Main
  var _o: (EM02O val | None) = None
  let _runner: _Runner

  new create(runner: _Runner) =>
    _runner = runner
    let o: EM02O val = recover EM02O end
    _o = o
    EM02Holder.take(o, this)

  be collect() =>
    @pony_triggergc(@pony_ctx())
    check()

  be check() =>
    _runner.done(1, true)

// EM03 (embed-gc-actor-val-field-send): Actor sends its self-referencing
// embedded val field. Message tracing must finish and Keeper can collect.
class EM03C
  var self_ref: (EM03C box | None) = None
  let n: U64 = 7
  new val create() => self_ref = this

actor EM03Keeper
  var _c: (EM03C val | None) = None
  let _runner: _Runner

  new create(runner: _Runner) => _runner = runner

  be take(c: EM03C val) =>
    _c = c
    @pony_triggergc(@pony_ctx())
    check()

  be check() =>
    match _c
    | let c: EM03C val =>
      _runner.done(2, c.n == 7, "bad " + c.n.string())
    else
      _runner.done(2, false, "none")
    end

actor EM03Main
  embed c: EM03C val = EM03C

  new create(runner: _Runner) =>
    EM03Keeper(runner).take(c)

// EM04 (embed-gc-nested-struct-start-message): S2 starts with S1, which starts
// with C. C and S2 go in one message, C first; receiver GC must trace S2.e.
class EM04C
  let x: U64 = 7

class EM04D
  let n: U64
  new create(n': U64) => n = n'

struct EM04S1
  embed c: EM04C = EM04C
  var x: U64 = 0
  new create() => None

struct EM04S2
  embed s: EM04S1 = EM04S1
  let e: EM04D
  new create(e': EM04D iso) => e = consume e'

actor EM04Receiver
  // Do not reorder: _c must be traced before _s.
  var _c: EM04C val
  var _s: EM04S2 val
  var _bad: U64 = 0
  let _runner: _Runner

  new create(runner: _Runner) =>
    _runner = runner
    _s = recover EM04S2(recover EM04D(0xDEADBEEF) end) end
    _c = _s.s.c

  // Do not reorder: c must precede s.
  be take(c: EM04C val, s: EM04S2 val) =>
    _c = c
    _s = s

  be check(i: U64) =>
    if _s.e.n != 0xDEADBEEF then _bad = _bad + 1 end
    if i == 200 then
      _runner.done(3, _bad == 0, "bad " + _bad.string())
    end

actor EM04Sender
  let _r: EM04Receiver
  var _last: EM04D = EM04D(0)

  new create(r: EM04Receiver) =>
    _r = r
    let s: EM04S2 val = recover EM04S2(recover EM04D(0xDEADBEEF) end) end
    _r.take(s.s.c, s)

  be churn(i: U64) =>
    var k: USize = 0
    while k < 2000 do
      _last = EM04D(i)
      k = k + 1
    end
    _r.check(i)
    if i < 200 then churn(i + 1) end

actor EM04Main
  new create(runner: _Runner) =>
    let r = EM04Receiver(runner)
    EM04Sender(r).churn(0)

// EM05 (embed-gc-remote-struct-and-field): Receiver gets a struct iso and
// keeps both the struct and its first embedded field, field first. Its GC must
// trace the struct's other field owned by Sender.
class EM05C
  var x: U64 = 7

class EM05D
  let n: U64
  new create(n': U64) => n = n'

struct EM05S
  embed c: EM05C = EM05C
  var d: EM05D
  new create(d': EM05D iso) => d = consume d'

actor EM05Receiver
  // Do not reorder: _c must be traced before _s.
  var _c: EM05C ref
  var _s: EM05S ref
  var _last: EM05D = EM05D(0)
  var _bad: U64 = 0
  let _main: EM05Main

  new create(main: EM05Main) =>
    _main = main
    _s = EM05S(recover EM05D(0) end)
    _c = _s.c

  be take(s: EM05S iso) =>
    let s': EM05S ref = consume s
    _s = s'
    _c = s'.c

  be churn(i: U64) =>
    var k: USize = 0
    while k < 2000 do
      _last = EM05D(i)
      k = k + 1
    end
    if _s.d.n != 0xDEADBEEF then _bad = _bad + 1 end
    if i < 200 then
      churn(i + 1)
    else
      _main.receiver_done(_bad)
    end

actor EM05Sender
  var _last: EM05D = EM05D(0)
  let _main: EM05Main

  new create(r: EM05Receiver, main: EM05Main) =>
    _main = main
    r.take(recover EM05S(recover EM05D(0xDEADBEEF) end) end)
    // Same sender, so take arrives before churn.
    r.churn(0)

  be churn(i: U64) =>
    var k: USize = 0
    while k < 2000 do
      _last = EM05D(i)
      k = k + 1
    end
    if i < 200 then
      churn(i + 1)
    else
      _main.sender_done()
    end

actor EM05Main
  let _runner: _Runner
  var _pending: USize = 2
  var _bad: U64 = 0

  new create(runner: _Runner) =>
    _runner = runner
    let r = EM05Receiver(this)
    EM05Sender(r, this).churn(0)

  be receiver_done(bad: U64) =>
    _bad = bad
    _part_done()

  be sender_done() =>
    _part_done()

  fun ref _part_done() =>
    _pending = _pending - 1
    if _pending == 0 then
      _runner.done(4, _bad == 0, "bad " + _bad.string())
    end

// EM06 (embed-gc-routed-tag-in-boxed-tuple): Sends C tag inside a boxed tuple
// union while C is embedded at the start of reachable struct S. A wrong trace
// trips pony_assert in pony_traceunknown (trace.c).
class EM06C
  var x: U64 = 1

  new create() =>
    None

class EM06D
  var y: U64 = 2

  new create() =>
    None

struct EM06S
  embed c: EM06C = EM06C
  var d: U64 = 3

  new create() =>
    None

actor EM06Receiver
  let _runner: _Runner
  let _d_str: String

  new create(runner: _Runner, d_str: String) =>
    _runner = runner
    _d_str = d_str

  be take(v: (None | (U64, (EM06C tag | EM06D tag)))) =>
    match v
    | (let n: U64, _) =>
      _runner.done(
        5, (n == 7) and (_d_str == "3"),
        "n=" + n.string() + " d=" + _d_str)
    else
      _runner.done(5, false, "mismatch")
    end

actor EM06Main
  new create(runner: _Runner) =>
    // Keep EM06S reachable and observed so EM06C gets PONY_EMBED_ROUTED.
    let s = EM06S
    let r = EM06Receiver(runner, s.d.string())
    let c: EM06C tag = EM06C
    r.take((U64(7), c))

// EM07 (embed-gc-struct-field-first-message): Struct's first embedded field
// and struct travel in one message, field first. Both sender and receiver must
// trace s.d.
class EM07C
  let x: U64 = 7

class EM07D
  let n: U64
  new create(n': U64) => n = n'

struct EM07S
  embed c: EM07C = EM07C
  let d: EM07D
  new create(d': EM07D iso) => d = consume d'

actor EM07Receiver
  // Do not reorder: _c must be traced before _s.
  var _c: EM07C val
  var _s: EM07S val
  var _bad: U64 = 0
  let _runner: _Runner

  new create(runner: _Runner) =>
    _runner = runner
    _s = recover EM07S(recover EM07D(0xDEADBEEF) end) end
    _c = _s.c

  // Do not reorder: c must precede s.
  be take(c: EM07C val, s: EM07S val) =>
    _c = c
    _s = s

  be check(i: U64) =>
    if _s.d.n != 0xDEADBEEF then _bad = _bad + 1 end
    if i == 200 then
      _runner.done(6, _bad == 0, "bad " + _bad.string())
    end

actor EM07Sender
  let _r: EM07Receiver
  var _last: EM07D = EM07D(0)

  new create(r: EM07Receiver) =>
    _r = r
    let s: EM07S val = recover EM07S(recover EM07D(0xDEADBEEF) end) end
    _r.take(s.c, s)

  be churn(i: U64) =>
    var k: USize = 0
    while k < 2000 do
      _last = EM07D(i)
      k = k + 1
    end
    _r.check(i)
    if i < 200 then churn(i + 1) end

actor EM07Main
  new create(runner: _Runner) =>
    let r = EM07Receiver(runner)
    EM07Sender(r).churn(0)

// EM08 (embed-gc-struct-field-separate-messages): Struct's first embedded
// field and struct travel in separate messages, field first. Receiver GC must
// trace s.d.
class EM08C
  let x: U64 = 7

class EM08D
  let n: U64
  new create(n': U64) => n = n'

struct EM08S
  embed c: EM08C = EM08C
  let d: EM08D
  new create(d': EM08D iso) => d = consume d'

actor EM08Receiver
  // Do not reorder: _c must be traced before _s.
  var _c: EM08C val
  var _s: EM08S val
  var _bad: U64 = 0
  let _runner: _Runner

  new create(runner: _Runner) =>
    _runner = runner
    _s = recover EM08S(recover EM08D(0xDEADBEEF) end) end
    _c = _s.c

  be take_c(c: EM08C val) =>
    _c = c

  be take_s(s: EM08S val) =>
    _s = s

  be check(i: U64) =>
    if _s.d.n != 0xDEADBEEF then _bad = _bad + 1 end
    if i == 200 then
      _runner.done(7, _bad == 0, "bad " + _bad.string())
    end

actor EM08Sender
  let _r: EM08Receiver
  var _last: EM08D = EM08D(0)

  new create(r: EM08Receiver) =>
    _r = r
    let s: EM08S val = recover EM08S(recover EM08D(0xDEADBEEF) end) end
    // Do not reorder: take_c must be sent before take_s.
    _r.take_c(s.c)
    _r.take_s(s)

  be churn(i: U64) =>
    var k: USize = 0
    while k < 2000 do
      _last = EM08D(i)
      k = k + 1
    end
    _r.check(i)
    if i < 200 then churn(i + 1) end

actor EM08Main
  new create(runner: _Runner) =>
    let r = EM08Receiver(runner)
    EM08Sender(r).churn(0)
