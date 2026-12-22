use @pony_ctx[Pointer[None]]()
use @pony_triggergc[None](ctx: Pointer[None])
use @record_final[None](id: U32)
use @final_count[U32](id: U32)

class _Outer
  let n: U64
  new create(fail: Bool) ? =>
    if fail then error end
    n = 1
  fun _final() => @record_final(0)

class _Inner
  let n: U64
  new create() => n = 1
  fun _final() => @record_final(1)

class _Holder
  embed inner: _Inner
  new create(fail: Bool) ? =>
    if fail then error end
    inner = _Inner

class _Escaped
  let n: U64
  new create(saved: Array[_Escaped], fail: Bool) ? =>
    n = 1
    saved.push(this)
    if fail then error end
  fun _final() => @record_final(2)

// Larger than HEAP_MAX in src/libponyrt/mem/heap.h, so the runtime allocates
// it in a large chunk.
class _Big
  var f0: U64 = 0
  var f1: U64 = 0
  var f2: U64 = 0
  var f3: U64 = 0
  var f4: U64 = 0
  var f5: U64 = 0
  var f6: U64 = 0
  var f7: U64 = 0
  var f8: U64 = 0
  var f9: U64 = 0
  var f10: U64 = 0
  var f11: U64 = 0
  var f12: U64 = 0
  var f13: U64 = 0
  var f14: U64 = 0
  var f15: U64 = 0
  var f16: U64 = 0
  var f17: U64 = 0
  var f18: U64 = 0
  var f19: U64 = 0
  var f20: U64 = 0
  var f21: U64 = 0
  var f22: U64 = 0
  var f23: U64 = 0
  var f24: U64 = 0
  var f25: U64 = 0
  var f26: U64 = 0
  var f27: U64 = 0
  var f28: U64 = 0
  var f29: U64 = 0
  var f30: U64 = 0
  var f31: U64 = 0
  var f32: U64 = 0
  var f33: U64 = 0
  var f34: U64 = 0
  var f35: U64 = 0
  var f36: U64 = 0
  var f37: U64 = 0
  var f38: U64 = 0
  var f39: U64 = 0
  var f40: U64 = 0
  var f41: U64 = 0
  var f42: U64 = 0
  var f43: U64 = 0
  var f44: U64 = 0
  var f45: U64 = 0
  var f46: U64 = 0
  var f47: U64 = 0
  var f48: U64 = 0
  var f49: U64 = 0
  var f50: U64 = 0
  var f51: U64 = 0
  var f52: U64 = 0
  var f53: U64 = 0
  var f54: U64 = 0
  var f55: U64 = 0
  var f56: U64 = 0
  var f57: U64 = 0
  var f58: U64 = 0
  var f59: U64 = 0
  var f60: U64 = 0
  var f61: U64 = 0
  var f62: U64 = 0
  var f63: U64 = 0
  var f64: U64 = 0
  var f65: U64 = 0
  var f66: U64 = 0
  var f67: U64 = 0
  var f68: U64 = 0
  var f69: U64 = 0
  var f70: U64 = 0
  var f71: U64 = 0
  var f72: U64 = 0
  var f73: U64 = 0
  var f74: U64 = 0
  var f75: U64 = 0
  var f76: U64 = 0
  var f77: U64 = 0
  var f78: U64 = 0
  var f79: U64 = 0
  new create(fail: Bool) ? =>
    if fail then error end
  fun _final() => @record_final(3)

class _PartialInner
  new create(fail: Bool) ? =>
    if fail then error end
  fun _final() => @record_final(4)

// The embed field's own constructor raises, and the class has its own _final.
class _OwnFinal
  embed inner: _PartialInner
  new create(fail: Bool) ? =>
    inner = _PartialInner(fail)?
  fun _final() => @record_final(5)

interface _Maker
  new create(fail: Bool) ?

primitive _Make
  // The error leaves this function without a try around the constructor call.
  fun outer(fail: Bool): _Outer ? =>
    _Outer(fail)?

  fun typeparam[A: _Maker ref](fail: Bool): A ? =>
    A(fail)?

  fun typeparam_in_try[A: _Maker ref](fail: Bool): (A | None) =>
    try A(fail)? else None end

actor Main
  let _env: Env

  new create(env: Env) =>
    _env = env
    let saved = Array[_Escaped]
    var i: USize = 0
    while i < 6 do
      let fail = (i % 3) != 0
      try _Outer(fail)? end
      try _Holder(fail)? end
      try _Escaped(saved, fail)? end
      try _Big(fail)? end
      try _OwnFinal(fail)? end
      try _Make.outer(fail)? end
      try _Make.typeparam[_Outer](fail)? end
      try _Make.typeparam[_Big](fail)? end
      _Make.typeparam_in_try[_Outer](fail)
      i = i + 1
    end
    saved.clear()
    @pony_triggergc(@pony_ctx())
    _finish()

  be _finish() =>
    // Constructors succeed only when i is 0 or 3, so each construction site
    // leaves two objects to finalise. _Outer has four construction sites, and
    // _Big has two.
    let outer = @final_count(0)
    let inner = @final_count(1)
    let escaped = @final_count(2)
    let big = @final_count(3)
    let partial_inner = @final_count(4)
    let own_final = @final_count(5)
    if (outer == 8) and (inner == 2) and (escaped == 2) and (big == 4) and
      (partial_inner == 2) and (own_final == 2)
    then
      _env.exitcode(1)
    else
      _env.err.print("finaliser counts: outer=" + outer.string() + ", inner="
        + inner.string() + ", escaped=" + escaped.string() + ", big="
        + big.string() + ", partial_inner=" + partial_inner.string()
        + ", own_final=" + own_final.string())
    end
