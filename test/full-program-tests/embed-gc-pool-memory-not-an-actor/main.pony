// Memory from the runtime's pool allocator, obtained through FFI, holds a
// struct. The struct's type is embedded in an actor elsewhere, but this memory
// is not an actor, and the GC must not treat it as one, whatever constant the
// struct's first field points to: a primitive instance or a string literal
// can hold bytes that read as an actor descriptor. Whether those bytes read as
// one depends on where the program is loaded, so a run can pass even when the
// lookup is wrong.
use @ponyint_pool_alloc_size[NullablePointer[S]](size: USize)
use @memset[Pointer[None]](p: NullablePointer[S] tag, c: I32, n: USize)

primitive P1
primitive P2
primitive P3
primitive P4

class D
  let n: U64

  new create(n': U64) =>
    n = n'

struct S
  var first: Any val = None
  var d: D = D(1)

  new create() =>
    None

actor Holder
  embed s: S = S

  be ping() =>
    None

actor Main
  let _env: Env
  let _blocks: Array[NullablePointer[S]] = Array[NullablePointer[S]]
  let _h: Holder = Holder
  var _i: USize = 0
  var _last: D = D(0)

  new create(env: Env) =>
    _env = env
    let firsts: Array[Any val] = [P1; P2; P3; P4; "a"; "bc"; "literal"; None]
    for first in firsts.values() do
      let np = @ponyint_pool_alloc_size(USize(64))
      @memset(np, 0, 64)
      try
        np()?.first = first
        np()?.d = D(42)
        _blocks.push(np)
      end
    end
    churn()

  be churn() =>
    var k: USize = 0
    while k < 1000 do
      _last = D(k.u64())
      k = k + 1
    end
    for np in _blocks.values() do
      try
        if np()?.d.n != 42 then _env.exitcode(1) end
      else
        _env.exitcode(1)
      end
    end
    _i = _i + 1
    if _i < 50 then churn() end
