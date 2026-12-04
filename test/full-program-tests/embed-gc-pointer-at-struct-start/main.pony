// A class holds a Pointer to the start of a struct before it holds the struct,
// and the struct starts with an embedded class, so its start is shared. The
// Pointer's visit must not stop the visits as the struct and as the class at
// its start from tracing their fields.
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

actor Main
  let _env: Env
  let _h: Holder = Holder
  var _i: USize = 0
  var _last: D = D(0)

  new create(env: Env) =>
    _env = env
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
    if (_h.s.d.n != 777777) or (_h.s.c.e.n != 888888) then
      _env.exitcode(1)
      return
    end
    _i = _i + 1
    if _i < 50 then churn() end
