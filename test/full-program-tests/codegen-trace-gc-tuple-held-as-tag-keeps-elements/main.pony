use @pony_exitcode[None](code: I32)
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

// Sender sends boxed tuples held only through tag. Their elements are boxes of
// their own, so the only references to the elements are the tuples' slots.
// A trace through tag keeps the elements alive, so after both actors collect
// garbage and Sender reuses the freed memory, Receiver still finds the same
// element values with `is`. The shapes cover an element held as a union, a
// nested boxed tuple, a tagged-pointer element, and a concrete object beside an
// inline tuple. A last shape sends objects that only the tuples reference, then
// new objects after the collections: if an old object had been collected, a new
// one could take its address.

class Foo

actor Receiver
  let _plain: Array[Any tag] = Array[Any tag]
  let _nested: Array[Any tag] = Array[Any tag]
  let _tagged: Array[Any tag] = Array[Any tag]
  let _mixed: Array[Any tag] = Array[Any tag]
  let _fresh: Array[Any tag] = Array[Any tag]
  let _fresh_new: Array[Any tag] = Array[Any tag]

  be plain(x: Any tag) =>
    _plain.push(x)
    @pony_triggergc(@pony_ctx())

  be nested(x: Any tag) =>
    _nested.push(x)
    @pony_triggergc(@pony_ctx())

  be tagged(x: Any tag) =>
    _tagged.push(x)
    @pony_triggergc(@pony_ctx())

  be mixed(x: Any tag) =>
    _mixed.push(x)
    @pony_triggergc(@pony_ctx())

  be fresh(x: Any tag) =>
    _fresh.push(x)
    @pony_triggergc(@pony_ctx())

  be fresh_new(x: Any tag) =>
    _fresh_new.push(x)

  be check(plain': Any tag, nested': Any tag, tagged': Any tag,
    mixed': Any tag)
  =>
    var good: USize = 0
    for s in _plain.values() do
      if s is plain' then good = good + 1 end
    end
    for s in _nested.values() do
      if s is nested' then good = good + 1 end
    end
    for s in _tagged.values() do
      if s is tagged' then good = good + 1 end
    end
    for s in _mixed.values() do
      if s is mixed' then good = good + 1 end
    end
    var reused: USize = 0
    for s in _fresh.values() do
      for t in _fresh_new.values() do
        if s is t then reused = reused + 1 end
      end
    end
    @pony_exitcode(if (good == 200) and (reused == 0) then 1 else 2 end)

actor Sender
  let _r: Receiver
  let _foo: Foo = Foo
  var _last: (U64 | None) = None
  var _last_foo: Foo = Foo

  new create(r: Receiver) =>
    _r = r
    send()

  be send() =>
    var k: USize = 0
    while k < 50 do
      let inner: (U64 | None) = U64(0x1122334455667788)
      _r.plain((inner, U8(3)))
      let deeper: (U64 | None) = U64(0x1122334455667788)
      let middle: (((U64 | None), U8) | None) = (deeper, U8(4))
      _r.nested((middle, U8(5)))
      let small: (U8 | None) = U8(7)
      _r.tagged((small, U8(8)))
      let held: (U64 | None) = U64(0x1122334455667788)
      _r.mixed((_foo, (held, U8(3)), U8(4)))
      _r.fresh((Foo, U8(9)))
      k = k + 1
    end
    churn(10)

  be churn(n: USize) =>
    // Allocate boxes the same size as the elements, with other values, so the
    // memory of an element that was collected gets reused.
    var i: USize = 0
    while i < 50000 do
      _last = U64(0x4141414141414141) + i.u64()
      _last_foo = Foo
      i = i + 1
    end
    @pony_triggergc(@pony_ctx())
    if n > 0 then
      churn(n - 1)
    else
      var j: USize = 0
      while j < 50 do
        _r.fresh_new((Foo, U8(9)))
        j = j + 1
      end
      let inner: (U64 | None) = U64(0x1122334455667788)
      let deeper: (U64 | None) = U64(0x1122334455667788)
      let middle: (((U64 | None), U8) | None) = (deeper, U8(4))
      let small: (U8 | None) = U8(7)
      let held: (U64 | None) = U64(0x1122334455667788)
      _r.check((inner, U8(3)), (middle, U8(5)), (small, U8(8)),
        (_foo, (held, U8(3)), U8(4)))
    end

actor Main
  new create(env: Env) =>
    Sender(Receiver)
