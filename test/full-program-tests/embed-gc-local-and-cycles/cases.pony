use @pony_ctx[Pointer[None]]()
use @pony_triggergc[None](ctx: Pointer[None])

// EG01 (embed-gc-actor-field-cycle): An actor's embedded field references
// itself. The actor's own collection reaches it via an interior pointer and
// must terminate. The discarded String(64) ensures the heap is non-empty.
class EG01C
  var self_ref: (EG01C | None) = None

actor EG01Main
  embed c: EG01C = EG01C
  let _runner: _Runner

  new create(runner: _Runner) =>
    _runner = runner
    c.self_ref = c
    String(64)
    @pony_triggergc(@pony_ctx())
    check()

  be check() =>
    _runner.done(0, true)

// EG02 (embed-gc-actor-nested-embed-cycle): An actor embeds E, which embeds F;
// F references itself. Collection must terminate.
class EG02F
  var self_ref: (EG02F | None) = None

class EG02E
  embed f: EG02F = EG02F

actor EG02Main
  embed e: EG02E = EG02E
  let _runner: _Runner

  new create(runner: _Runner) =>
    _runner = runner
    e.f.self_ref = e.f
    String(64)
    @pony_triggergc(@pony_ctx())
    check()

  be check() =>
    _runner.done(1, true)

// EG03 (embed-gc-actor-struct-start-own): Actor embeds a struct starting with
// an embedded class and keeps that field in _c. Collection reaches the struct
// address as _c without a heap chunk; s.d must still survive.
class EG03C
  var x: U64 = 7

class EG03D
  let n: U64

  new create(n': U64) =>
    n = n'

struct EG03S
  embed c: EG03C = EG03C
  var d: EG03D = EG03D(0xDEADBEEF)

  new create() =>
    None

actor EG03Main
  embed s: EG03S = EG03S
  var _c: EG03C
  var _last: EG03D = EG03D(0)
  var _bad: U64 = 0
  let _runner: _Runner

  new create(runner: _Runner) =>
    _runner = runner
    _c = s.c
    churn(0)

  be churn(i: U64) =>
    var k: USize = 0
    while k < 2000 do
      _last = EG03D(i)
      k = k + 1
    end
    @pony_triggergc(@pony_ctx())
    if s.d.n != 0xDEADBEEF then _bad = _bad + 1 end
    if i < 50 then
      churn(i + 1)
    else
      _runner.done(2, _bad == 0, "bad " + _bad.string())
    end

// EG04 (embed-gc-class-field-only): Actor keeps only an embedded field from
// the middle of an object, not its enclosing object. The field's own
// references must still be traced.
class EG04D
  let n: U64

  new create(n': U64) =>
    n = n'

class EG04C
  var d: EG04D = EG04D(0xDEADBEEF)

class EG04A
  var x: U64 = 0
  embed c: EG04C = EG04C

actor EG04Main
  let _c: EG04C
  var _last: EG04A = EG04A
  var _bad: U64 = 0
  let _runner: _Runner

  new create(runner: _Runner) =>
    _runner = runner
    let a: EG04A ref = EG04A
    _c = a.c
    churn(0)

  be churn(i: U64) =>
    var k: USize = 0
    while k < 2000 do
      let a: EG04A ref = EG04A
      a.x = i
      a.c.d = EG04D(i)
      _last = a
      k = k + 1
    end
    if _c.d.n != 0xDEADBEEF then _bad = _bad + 1 end
    if i < 200 then
      churn(i + 1)
    else
      _runner.done(3, _bad == 0, "bad " + _bad.string())
    end

// EG05 (embed-gc-embedded-field-cycle): Embedded objects forming self and
// mutual cycles reached via interior pointers. Collection must terminate.
class EG05C
  var other: (EG05C | None) = None
  var n: U64 = 7

class EG05A
  embed c: EG05C = EG05C

actor EG05Main
  var _self: EG05C
  var _pair: EG05C
  var _i: USize = 0
  let _runner: _Runner

  new create(runner: _Runner) =>
    _runner = runner
    let a: EG05A ref = EG05A
    a.c.other = a.c
    _self = a.c
    let b: EG05A ref = EG05A
    let d: EG05A ref = EG05A
    b.c.other = d.c
    d.c.other = b.c
    _pair = b.c
    churn()

  be churn() =>
    var k: USize = 0
    while k < 1000 do
      let s = String(64)
      s.append("abcdefgh")
      k = k + 1
    end
    _i = _i + 1
    if _i < 50 then
      churn()
    else
      _runner.done(4, true)
    end

// EG06 (embed-gc-large-struct-field-first-mark): Struct larger than a small
// heap chunk starts with embedded c. Actor traces _c before _s; s.d must still
// survive.
class EG06C
  let x: U64 = 7

class EG06D
  let n: U64

  new create(n': U64) =>
    n = n'

struct EG06Pad
  var p0: U64 = 0
  var p1: U64 = 0
  var p2: U64 = 0
  var p3: U64 = 0
  var p4: U64 = 0
  var p5: U64 = 0
  var p6: U64 = 0
  var p7: U64 = 0
  var p8: U64 = 0
  var p9: U64 = 0
  var p10: U64 = 0
  var p11: U64 = 0
  var p12: U64 = 0
  var p13: U64 = 0
  var p14: U64 = 0
  var p15: U64 = 0

  new create() =>
    None

struct EG06S
  embed c: EG06C = EG06C
  embed pad0: EG06Pad = EG06Pad
  embed pad1: EG06Pad = EG06Pad
  embed pad2: EG06Pad = EG06Pad
  embed pad3: EG06Pad = EG06Pad
  embed pad4: EG06Pad = EG06Pad
  let d: EG06D

  new create(d': EG06D) =>
    d = d'

actor EG06Main
  // Do not reorder: _c must be traced before _s.
  let _c: EG06C
  let _s: EG06S
  var _last: EG06D = EG06D(0)
  var _bad: U64 = 0
  let _runner: _Runner

  new create(runner: _Runner) =>
    _runner = runner
    _s = EG06S(EG06D(0xDEADBEEF))
    _c = _s.c
    churn(0)

  be churn(i: U64) =>
    var k: USize = 0
    while k < 2000 do
      _last = EG06D(i)
      k = k + 1
    end
    if _s.d.n != 0xDEADBEEF then _bad = _bad + 1 end
    if i < 200 then
      churn(i + 1)
    else
      _runner.done(5, _bad == 0, "bad " + _bad.string())
    end

// EG07 (embed-gc-nested-struct-start-local): S2 starts with S1, which starts
// with C, so all three share an address. Each level's field must survive.
class EG07D
  let n: U64
  new create(n': U64) => n = n'

class EG07C
  var e: EG07D = EG07D(0xDEADBEEF)

struct EG07S1
  embed c: EG07C = EG07C
  var d: EG07D = EG07D(0xDEADBEEF)
  new create() => None

struct EG07S2
  embed s: EG07S1 = EG07S1
  var f: EG07D = EG07D(0xDEADBEEF)
  new create() => None

actor EG07Main
  // Do not reorder: GC must visit _c, then _s1, then _s2.
  let _c: EG07C
  let _s1: EG07S1
  let _s2: EG07S2
  var _last: EG07D = EG07D(0)
  var _bad: U64 = 0
  let _runner: _Runner

  new create(runner: _Runner) =>
    _runner = runner
    let s2 = EG07S2
    _c = s2.s.c
    _s1 = s2.s
    _s2 = s2
    churn(0)

  be churn(i: U64) =>
    var k: USize = 0
    while k < 2000 do
      _last = EG07D(i)
      k = k + 1
    end
    if _c.e.n != 0xDEADBEEF then _bad = _bad + 1 end
    if _s1.d.n != 0xDEADBEEF then _bad = _bad + 1 end
    if _s2.f.n != 0xDEADBEEF then _bad = _bad + 1 end
    if i < 200 then
      churn(i + 1)
    else
      _runner.done(6, _bad == 0, "bad " + _bad.string())
    end

// EG08 (embed-gc-struct-field-first-mark): Struct starts with embedded c.
// Actor declares _c before _s so GC visits c first; s.d must survive.
class EG08C
  let x: U64 = 7

class EG08D
  let n: U64
  new create(n': U64) => n = n'

struct EG08S
  embed c: EG08C = EG08C
  let d: EG08D
  new create(d': EG08D) => d = d'

actor EG08Main
  // Do not reorder: _c must be traced before _s.
  let _c: EG08C
  let _s: EG08S
  var _last: EG08D = EG08D(0)
  var _bad: U64 = 0
  let _runner: _Runner

  new create(runner: _Runner) =>
    _runner = runner
    _s = EG08S(EG08D(0xDEADBEEF))
    _c = _s.c
    churn(0)

  be churn(i: U64) =>
    var k: USize = 0
    while k < 2000 do
      _last = EG08D(i)
      k = k + 1
    end
    if _s.d.n != 0xDEADBEEF then _bad = _bad + 1 end
    if i < 200 then
      churn(i + 1)
    else
      _runner.done(7, _bad == 0, "bad " + _bad.string())
    end

// EG09 (embed-gc-struct-field-first-through-interface): Actor holds _s's first
// embedded field in _c (typed as interface EG09I), declared before _s so GC
// traces _c via pony_traceunknown_routed first. _s.d must survive.
interface EG09I
  fun x_eg09(): U64

class EG09C
  fun x_eg09(): U64 =>
    7

class EG09D
  let n: U64

  new create(n': U64) =>
    n = n'

struct EG09S
  embed c: EG09C = EG09C
  let d: EG09D

  new create(d': EG09D) =>
    d = d'

actor EG09Main
  // Do not reorder: _c must be traced before _s.
  let _c: EG09I
  let _s: EG09S
  var _last: EG09D = EG09D(0)
  var _bad: U64 = 0
  let _runner: _Runner

  new create(runner: _Runner) =>
    _runner = runner
    _s = EG09S(EG09D(0xDEADBEEF))
    _c = _s.c
    churn(0)

  be churn(i: U64) =>
    var k: USize = 0
    while k < 2000 do
      _last = EG09D(i)
      k = k + 1
    end
    if _s.d.n != 0xDEADBEEF then _bad = _bad + 1 end
    if i < 200 then
      churn(i + 1)
    else
      _runner.done(8, _bad == 0, "bad " + _bad.string())
    end

// EG10 (embed-gc-struct-field-first-through-nested-union): Actor holds a
// struct's first embedded field in a union with an intersection; EG10K keeps
// the intersection populated. A wrong trace trips pony_assert in
// pony_traceunknown (trace.c).
struct EG10S
  embed c: EG10C = EG10C
  var x: U8 = 0

  new create() =>
    None

class EG10C
  var v: U64 = 0

  new create() =>
    None

interface EG10I1
  fun i1_eg10(): U8

interface EG10I2
  fun i2_eg10(): U8

class val EG10K is (EG10I1 & EG10I2)
  fun i1_eg10(): U8 =>
    1

  fun i2_eg10(): U8 =>
    2

actor EG10Main
  // Do not reorder: _f must be traced before _s.
  var _f: (EG10C tag | (EG10I1 val & EG10I2 val))
  var _s: EG10S
  var _n: U32 = 0
  let _runner: _Runner

  new create(runner: _Runner) =>
    _runner = runner
    _s = EG10S
    _f = _s.c
    tick()

  be tick() =>
    _n = _n + 1
    let junk = Array[U8].init(0, 4096)
    if _n < 20 then
      tick()
    else
      _runner.done(9, true)
    end

// EG11 (embed-gc-visit-set-keyed-by-type): T starts with S, which starts with
// C. Actor keeps C twice (_c1, _c2) and S, without T, so the GC visit set must
// distinguish (addr, C) from (addr, S) and keep s.d alive.
class EG11D
  let n: U64

  new create(n': U64) =>
    n = n'

class EG11C
  var e: EG11D = EG11D(1)

struct EG11S
  embed c: EG11C = EG11C
  var d: EG11D = EG11D(0xDEADBEEF)

  new create() =>
    None

struct EG11T
  embed s: EG11S = EG11S
  var y: U64 = 0

  new create() =>
    None

actor EG11Main
  // Do not reorder: GC must visit _c1, then _c2, then _s.
  let _c1: EG11C
  let _c2: EG11C
  let _s: EG11S
  var _last: EG11D = EG11D(0)
  var _bad: U64 = 0
  let _runner: _Runner

  new create(runner: _Runner) =>
    _runner = runner
    let t = EG11T
    _c1 = t.s.c
    _c2 = t.s.c
    _s = t.s
    churn(0)

  be churn(i: U64) =>
    var k: USize = 0
    while k < 2000 do
      _last = EG11D(i)
      k = k + 1
    end
    if _s.d.n != 0xDEADBEEF then _bad = _bad + 1 end
    if i < 200 then
      churn(i + 1)
    else
      _runner.done(10, _bad == 0, "bad " + _bad.string())
    end

// EG12 (embed-gc-struct-fields-without-the-struct): Actor keeps a struct's
// first two embedded fields (both same-type and mixed-type) without the
// struct. The second field's references must survive GC.
class EG12D
  let n: U64
  new create(n': U64) => n = n'

class EG12C
  var d: EG12D
  new create(n: U64) => d = EG12D(n)

class EG12E
  var x: U64 = 1

class EG12F
  var d: EG12D = EG12D(0xDEADBEEF)

struct EG12Same
  embed a: EG12C = EG12C(1)
  embed b: EG12C = EG12C(0xDEADBEEF)
  new create() => None

struct EG12Mixed
  embed e: EG12E = EG12E
  embed f: EG12F = EG12F
  new create() => None

actor EG12Main
  // Do not reorder: first embedded fields (_a, _e) must be traced before
  // second embedded fields (_b, _f).
  let _a: EG12C
  let _b: EG12C
  let _e: EG12E
  let _f: EG12F
  var _last: EG12D = EG12D(0)
  var _bad: U64 = 0
  let _runner: _Runner

  new create(runner: _Runner) =>
    _runner = runner
    let same = EG12Same
    _a = same.a
    _b = same.b
    let mixed = EG12Mixed
    _e = mixed.e
    _f = mixed.f
    churn(0)

  be churn(i: U64) =>
    var k: USize = 0
    while k < 2000 do
      _last = EG12D(i)
      k = k + 1
    end
    if _b.d.n != 0xDEADBEEF then _bad = _bad + 1 end
    if _f.d.n != 0xDEADBEEF then _bad = _bad + 1 end
    if i < 200 then
      churn(i + 1)
    else
      _runner.done(11, _bad == 0, "bad " + _bad.string())
    end

// EG13 (embed-gc-struct-first-field-only): Actor keeps only a struct's first
// embedded field; its field d must survive GC.
class EG13D
  let n: U64
  new create(n': U64) => n = n'

class EG13C
  var d: EG13D = EG13D(0xDEADBEEF)

struct EG13S
  embed c: EG13C = EG13C
  var x: U64 = 0
  new create() => None

actor EG13Main
  let _c: EG13C
  var _last: EG13D = EG13D(0)
  var _bad: U64 = 0
  let _runner: _Runner

  new create(runner: _Runner) =>
    _runner = runner
    let s = EG13S
    _c = s.c
    churn(0)

  be churn(i: U64) =>
    var k: USize = 0
    while k < 2000 do
      _last = EG13D(i)
      k = k + 1
    end
    if _c.d.n != 0xDEADBEEF then _bad = _bad + 1 end
    if i < 200 then
      churn(i + 1)
    else
      _runner.done(12, _bad == 0, "bad " + _bad.string())
    end
