use @pony_exitcode[None](code: I32)
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

// Sender sends ((U64 | None), U8) as the first element of a tuple, held
// through a tag element type: Any tag, an alias of Any tag, and an A! with
// A = Any iso, which aliases as tag. The outer tuple is boxed and holds that
// element inline. The U64 inside it is a box of its own, referenced only from
// the inline element. A trace through the tag element keeps the U64 alive, so
// after both actors collect garbage and Sender reuses the freed memory,
// Receiver still finds the same element values with `is`. A last shape holds
// the element boxed, as a value of type Any tag, instead of inline.

type Tg is Any tag

actor Receiver[A: Any iso]
  let _plain: Array[((Any tag, U8) | None)] = Array[((Any tag, U8) | None)]
  let _alias: Array[((A!, U8) | None)] = Array[((A!, U8) | None)]
  let _named: Array[((Tg, U8) | None)] = Array[((Tg, U8) | None)]
  let _boxed: Array[((Any tag, U8) | None)] = Array[((Any tag, U8) | None)]

  be plain(x: ((Any tag, U8) | None)) =>
    _plain.push(x)
    @pony_triggergc(@pony_ctx())

  be alias(x: ((A!, U8) | None)) =>
    _alias.push(x)
    @pony_triggergc(@pony_ctx())

  be named(x: ((Tg, U8) | None)) =>
    _named.push(x)
    @pony_triggergc(@pony_ctx())

  be boxed(x: ((Any tag, U8) | None)) =>
    _boxed.push(x)
    @pony_triggergc(@pony_ctx())

  be check(plain': Any tag, alias': Any tag, named': Any tag,
    boxed': Any tag)
  =>
    var good: USize = 0
    for s in _plain.values() do
      match s
      | (let e: Any tag, _) => if e is plain' then good = good + 1 end
      end
    end
    for s in _alias.values() do
      match s
      | (let e: Any tag, _) => if e is alias' then good = good + 1 end
      end
    end
    for s in _named.values() do
      match s
      | (let e: Any tag, _) => if e is named' then good = good + 1 end
      end
    end
    for s in _boxed.values() do
      match s
      | (let e: Any tag, _) => if e is boxed' then good = good + 1 end
      end
    end
    @pony_exitcode(if good == 200 then 1 else 2 end)

actor Sender
  let _r: Receiver[Any iso]
  var _last: (U64 | None) = None

  new create(r: Receiver[Any iso]) =>
    _r = r
    send()

  be send() =>
    var k: USize = 0
    while k < 50 do
      let inner: (U64 | None) = U64(0x1122334455667788)
      let first: ((U64 | None), U8) = (inner, U8(3))
      _r.plain((first, U8(4)))
      let inner': (U64 | None) = U64(0x1122334455667788)
      let first': ((U64 | None), U8) = (inner', U8(3))
      _r.alias((first', U8(4)))
      let inner'': (U64 | None) = U64(0x1122334455667788)
      let first'': ((U64 | None), U8) = (inner'', U8(3))
      _r.named((first'', U8(4)))
      let inner3: (U64 | None) = U64(0x1122334455667788)
      let first3: Any tag = (inner3, U8(3))
      _r.boxed((first3, U8(4)))
      k = k + 1
    end
    churn(10)

  be churn(n: USize) =>
    // Allocate boxes the same size as the U64s, with other values, so the
    // memory of a U64 that was collected gets reused.
    var i: USize = 0
    while i < 50000 do
      _last = U64(0x4141414141414141) + i.u64()
      i = i + 1
    end
    @pony_triggergc(@pony_ctx())
    if n > 0 then
      churn(n - 1)
    else
      let inner: (U64 | None) = U64(0x1122334455667788)
      let first: ((U64 | None), U8) = (inner, U8(3))
      let inner': (U64 | None) = U64(0x1122334455667788)
      let first': ((U64 | None), U8) = (inner', U8(3))
      _r.check(first, first', first, first)
    end

actor Main
  new create(env: Env) =>
    Sender(Receiver[Any iso])
