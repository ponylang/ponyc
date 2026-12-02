// Main sends a Receiver a holder whose Pointer to the start of a struct comes
// before the struct itself, and the struct starts with an embedded class, so
// its start is shared. The Pointer's visit must not stop the send from tracing
// the struct and the class at its start, or the struct's field isn't counted
// for the Receiver and Main frees it while the Receiver still holds it.
use @memmove[Pointer[U8]](dst: S tag, src: S tag, n: USize)

class C
  var e: D = D(888888)

class D
  let n: U64

  new create(n': U64) =>
    n = n'

struct S
  embed c: C = C
  var d: D = D(777777)

  new create() =>
    None

class Holder
  var p: Pointer[U8]
  var s: S

  new create() =>
    let s' = S
    p = @memmove(s', s', 0)
    s = s'

actor Receiver
  let _env: Env
  var _h: Holder = Holder
  var _stop: Bool = false

  new create(env: Env) =>
    _env = env

  be take(h: Holder iso) =>
    _h = consume h
    check()

  be stop() =>
    _stop = true

  be check() =>
    var k: USize = 0
    while k < 200 do
      D(k.u64())
      k = k + 1
    end
    if (_h.s.d.n != 777777) or (_h.s.c.e.n != 888888) then
      _env.exitcode(1)
      return
    end
    if not _stop then check() end

actor Main
  var _last: D = D(0)
  var _i: USize = 0
  let _r: Receiver

  new create(env: Env) =>
    _r = Receiver(env)
    let h: Holder iso = recover iso Holder end
    _r.take(consume h)
    churn()

  fun @runtime_override_defaults(rto: RuntimeOptions) =>
    rto.ponygcinitial = 0
    rto.ponygcfactor = 1.0

  be churn() =>
    var k: USize = 0
    while k < 10000 do
      _last = D(k.u64())
      k = k + 1
    end
    _i = _i + 1
    if _i < 300 then churn() else _r.stop() end
