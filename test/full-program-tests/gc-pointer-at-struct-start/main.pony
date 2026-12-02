// A class holds a Pointer to the start of a struct before it holds the struct
// itself, so a mark visits the Pointer first. A Pointer has no trace function;
// its visit must not mark the struct's allocation as traced, or the struct's
// field is freed while it is still reachable.
use @memmove[Pointer[U8]](dst: S tag, src: S tag, n: USize)

class D
  let n: U64

  new create(n': U64) =>
    n = n'

struct S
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
    if _h.s.d.n != 777777 then
      _env.exitcode(1)
      return
    end
    _i = _i + 1
    if _i < 50 then churn() end
