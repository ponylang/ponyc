use "lib:codegen-trace-additional"

use @raw_cast[Pointer[None]](p: Pointer[None])
use @gc_local[Pointer[None]](target: Pointer[None])
use @gc_local_snapshot[Pointer[None]](target: Pointer[None])
use @gc_local_snapshot_destroy[None](obj_map: Pointer[None])
use @objectmap_size[USize](obj_map: Pointer[None])
use @objectmap_has_object[Bool](obj_map: Pointer[None], address: Pointer[None])
use @objectmap_has_object_rc[Bool](
  obj_map: Pointer[None], address: Pointer[None], rc: USize)
use @gc_heap_next_gc[USize](target: Pointer[None])
use @gc_foreign_has_object[Bool](target: Pointer[None], address: Pointer[None])
use @pony_ctx[Pointer[None]]()
use @pony_triggergc[None](ctx: Pointer[None])

class CO01C

struct CO01S
  var c: CO01C = CO01C
  new create() => None

actor CO01Owner
  let _s: CO01S ref

  new create(main: CO01Main) =>
    _s = CO01S
    let np: NullablePointer[CO01S ref] tag = NullablePointer[CO01S ref](_s)
    main.take(np, digestof _s, digestof _s.c)

actor CO01Main
  var _np: NullablePointer[CO01S ref] tag = NullablePointer[CO01S ref].none()
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    CO01Owner(this)

  be take(np: NullablePointer[CO01S ref] tag, s: USize, c: USize) =>
    _np = np
    @pony_triggergc(@pony_ctx())
    check(s, c)

  be check(s: USize, c: USize) =>
    let gc_ran = @gc_heap_next_gc(digestof this) != 0
    let s_referenced = @gc_foreign_has_object(digestof this, s)
    let c_referenced = @gc_foreign_has_object(digestof this, c)
    _runner.done(
      _idx, gc_ran and s_referenced and not c_referenced,
      "gc=" + gc_ran.string() + " s=" + s_referenced.string() +
      " c=" + c_referenced.string())

trait CO02T
trait CO02U

class CO02C is (CO02T & CO02U)
  var s: String ref = String

actor CO02Holder
  var _f: (CO02T tag | CO02U box | None) = None
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx

  be take(x: CO02T tag, c_addr: USize, field_addr: USize) =>
    _f = x
    @pony_triggergc(@pony_ctx())
    after_gc(c_addr, field_addr)

  be after_gc(c_addr: USize, field_addr: USize) =>
    let gc_ran = @gc_heap_next_gc(digestof this) != 0
    let has_c = @gc_foreign_has_object(digestof this, c_addr)
    let has_field = @gc_foreign_has_object(digestof this, field_addr)
    _runner.done(
      _idx, gc_ran and has_c and not has_field,
      "gc=" + gc_ran.string() + " has_c=" + has_c.string() +
      " has_field=" + has_field.string())

actor CO02Main
  let _c: CO02C ref = CO02C

  new create(runner: _Runner, idx: USize) =>
    CO02Holder(runner, idx).take(_c, digestof _c, digestof _c.s)

class CO03A

class CO03B
  let a: CO03A = CO03A

actor CO03Owner
  new create(main: CO03Main) =>
    let b: CO03B iso = recover CO03B end
    let t: CO03B tag = b
    main.take(consume b, t)

actor CO03Main
  // Do not reorder: tag fields _t and _t2 flank _i so GC traces tag first.
  var _t: (CO03B tag | None) = None
  var _i: (CO03B iso | None) = None
  var _t2: (CO03B tag | None) = None
  var _a: USize = 0
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    CO03Owner(this)

  be take(i: CO03B iso, t: CO03B tag) =>
    _a = digestof i.a
    _t = t
    _i = consume i
    _t2 = t
    @pony_triggergc(@pony_ctx())
    check()

  be check() =>
    let gc_ran = @gc_heap_next_gc(digestof this) != 0
    let a_still_referenced = @gc_foreign_has_object(digestof this, _a)
    _runner.done(
      _idx, gc_ran and a_still_referenced,
      "gc=" + gc_ran.string() + " a=" + a_still_referenced.string())

class CO04A

class CO04B
  let a: CO04A = CO04A
  // GC traces a val object's fields only if its type can reference an actor.
  let actor_field: (CO04Main | None) = None

actor CO04Owner
  new create(main: CO04Main) =>
    let b: CO04B val = recover CO04B end
    main.take(b, b)

actor CO04Main
  // Do not reorder: tag fields _t and _t2 flank _v so GC traces tag first.
  var _t: (CO04B tag | None) = None
  var _v: (CO04B val | None) = None
  var _t2: (CO04B tag | None) = None
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    CO04Owner(this)

  be take(v: CO04B val, t: CO04B tag) =>
    _t = t
    _v = v
    _t2 = t
    @pony_triggergc(@pony_ctx())
    check()

  be check() =>
    let gc_ran = @gc_heap_next_gc(digestof this) != 0
    let a_still_referenced =
      match _v
      | let v: CO04B val => @gc_foreign_has_object(digestof this, digestof v.a)
      else
        false
      end
    _runner.done(
      _idx, gc_ran and a_still_referenced,
      "gc=" + gc_ran.string() + " a=" + a_still_referenced.string())

class CO05A

class CO05B
  let a: CO05A = CO05A
  // GC traces a val object's fields only if its type can reference an actor.
  let actor_field: (CO05Main | None) = None

class CO05C
  let b: CO05B val
  // GC traces a val object's fields only if its type can reference an actor.
  let actor_field: (CO05Main | None) = None
  new val create(b': CO05B val) => b = b'

actor CO05Owner
  new create(main: CO05Main) =>
    let b: CO05B val = recover CO05B end
    main.take_c(CO05C(b))
    main.take_t(b)

actor CO05Main
  // Even though _c precedes _t, GC traces _t directly before walking
  // CO05C's field b.
  var _c: (CO05C val | None) = None
  var _t: (CO05B tag | None) = None
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    CO05Owner(this)

  be take_c(c: CO05C val) =>
    _c = c

  be take_t(t: CO05B tag) =>
    _t = t
    @pony_triggergc(@pony_ctx())
    check()

  be check() =>
    let gc_ran = @gc_heap_next_gc(digestof this) != 0
    let a_still_referenced =
      match _c
      | let c: CO05C val =>
        @gc_foreign_has_object(digestof this, digestof c.b.a)
      else
        false
      end
    _runner.done(
      _idx, gc_ran and a_still_referenced,
      "gc=" + gc_ran.string() + " a=" + a_still_referenced.string())

class CO06A

class CO06B
  let a: CO06A = CO06A

class val CO06C

trait tag CO06Receiver
  be receive(t: ((CO06B iso, U64) | CO06C val))

actor CO06Main is CO06Receiver
  var _map_before: Pointer[None] = Pointer[None]
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    let r: CO06Receiver = this
    r.receive((recover CO06B end, U64(7)))
    _map_before = @gc_local_snapshot(digestof this)

  be receive(t: ((CO06B val, U64) | CO06C val)) =>
    match t
    | (let b: CO06B val, let _: U64) =>
      let b' = @raw_cast[CO06B ref](digestof b)
      let map_after = @gc_local(digestof this)
      let b_before =
        @objectmap_has_object_rc(_map_before, digestof b', USize(1))
      let a_before =
        @objectmap_has_object_rc(_map_before, digestof b'.a, USize(1))
      let b_after = @objectmap_has_object_rc(map_after, digestof b', USize(0))
      let a_after = @objectmap_has_object_rc(map_after, digestof b'.a, USize(0))
      @gc_local_snapshot_destroy(_map_before)
      _runner.done(
        _idx, b_before and a_before and b_after and a_after,
        "b_before=" + b_before.string() + " a_before=" + a_before.string() +
        " b_after=" + b_after.string() + " a_after=" + a_after.string())
    else
      @gc_local_snapshot_destroy(_map_before)
      _runner.done(_idx, false, "unexpected match arm")
    end

class CO07A

class CO07B
  let a: CO07A = CO07A

trait tag CO07Receiver
  be receive(b: CO07B iso)

actor CO07Main is CO07Receiver
  var _map_before: Pointer[None] = Pointer[None]
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    let r: CO07Receiver = this
    r.receive(recover CO07B end)
    _map_before = @gc_local_snapshot(digestof this)

  be receive(b: CO07B val) =>
    let b' = @raw_cast[CO07B ref](digestof b)
    let map_after = @gc_local(digestof this)
    let b_before = @objectmap_has_object_rc(_map_before, digestof b', USize(1))
    let a_before =
      @objectmap_has_object_rc(_map_before, digestof b'.a, USize(1))
    let b_after = @objectmap_has_object_rc(map_after, digestof b', USize(0))
    let a_after = @objectmap_has_object_rc(map_after, digestof b'.a, USize(0))
    @gc_local_snapshot_destroy(_map_before)
    _runner.done(
      _idx, b_before and a_before and b_after and a_after,
      "b_before=" + b_before.string() + " a_before=" + a_before.string() +
      " b_after=" + b_after.string() + " a_after=" + a_after.string())

class CO08A

interface CO08Readable
  fun read_co08(): None

interface CO08Writable
  fun write_co08(): None

class CO08B is (CO08Readable & CO08Writable)
  let a: CO08A = CO08A
  fun read_co08(): None => None
  fun write_co08(): None => None

trait tag CO08Receiver
  be receive(b: (CO08Readable iso & CO08Writable iso))

actor CO08Main is CO08Receiver
  var _map_before: Pointer[None] = Pointer[None]
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    let r: CO08Receiver = this
    r.receive(recover CO08B end)
    _map_before = @gc_local_snapshot(digestof this)

  be receive(b: (CO08Readable val & CO08Writable val)) =>
    match b
    | let b': CO08B val =>
      let b'' = @raw_cast[CO08B ref](digestof b')
      let map_after = @gc_local(digestof this)
      let b_before =
        @objectmap_has_object_rc(_map_before, digestof b'', USize(1))
      let a_before =
        @objectmap_has_object_rc(_map_before, digestof b''.a, USize(1))
      let b_after = @objectmap_has_object_rc(map_after, digestof b'', USize(0))
      let a_after =
        @objectmap_has_object_rc(map_after, digestof b''.a, USize(0))
      @gc_local_snapshot_destroy(_map_before)
      _runner.done(
        _idx, b_before and a_before and b_after and a_after,
        "b_before=" + b_before.string() + " a_before=" + a_before.string() +
        " b_after=" + b_after.string() + " a_after=" + a_after.string())
    else
      @gc_local_snapshot_destroy(_map_before)
      _runner.done(_idx, false, "unexpected match arm")
    end

class CO09A

class CO09B
  let a: CO09A = CO09A

trait tag CO09Receiver
  be receive(t: (CO09B iso, CO09B iso))

actor CO09Main is CO09Receiver
  var _map_before: Pointer[None] = Pointer[None]
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    let r: CO09Receiver = this
    r.receive((recover CO09B end, recover CO09B end))
    _map_before = @gc_local_snapshot(digestof this)

  be receive(t: (CO09B val, CO09B val)) =>
    (let b1, let b2) = t
    let b1' = @raw_cast[CO09B ref](digestof b1)
    let b2' = @raw_cast[CO09B ref](digestof b2)
    let map_after = @gc_local(digestof this)
    let b1_before =
      @objectmap_has_object_rc(_map_before, digestof b1', USize(1))
    let a1_before =
      @objectmap_has_object_rc(_map_before, digestof b1'.a, USize(1))
    let b2_before =
      @objectmap_has_object_rc(_map_before, digestof b2', USize(1))
    let a2_before =
      @objectmap_has_object_rc(_map_before, digestof b2'.a, USize(1))
    let b1_after = @objectmap_has_object_rc(map_after, digestof b1', USize(0))
    let a1_after = @objectmap_has_object_rc(map_after, digestof b1'.a, USize(0))
    let b2_after = @objectmap_has_object_rc(map_after, digestof b2', USize(0))
    let a2_after = @objectmap_has_object_rc(map_after, digestof b2'.a, USize(0))
    let ok =
      b1_before and a1_before and b2_before and a2_before and
      b1_after and a1_after and b2_after and a2_after
    @gc_local_snapshot_destroy(_map_before)
    _runner.done(
      _idx, ok,
      "b1=" + b1_before.string() + "/" + b1_after.string() +
      " a1=" + a1_before.string() + "/" + a1_after.string() +
      " b2=" + b2_before.string() + "/" + b2_after.string() +
      " a2=" + a2_before.string() + "/" + a2_after.string())

class CO10A

class CO10B
  let a: CO10A = CO10A

trait tag CO10Receiver
  be receive(b: (CO10B iso | None))

actor CO10Main is CO10Receiver
  var _map_before: Pointer[None] = Pointer[None]
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    let r: CO10Receiver = this
    r.receive(recover CO10B end)
    _map_before = @gc_local_snapshot(digestof this)

  be receive(b: (CO10B val | None)) =>
    match b
    | let b': CO10B val =>
      let b'' = @raw_cast[CO10B ref](digestof b')
      let map_after = @gc_local(digestof this)
      let b_before =
        @objectmap_has_object_rc(_map_before, digestof b'', USize(1))
      let a_before =
        @objectmap_has_object_rc(_map_before, digestof b''.a, USize(1))
      let b_after = @objectmap_has_object_rc(map_after, digestof b'', USize(0))
      let a_after =
        @objectmap_has_object_rc(map_after, digestof b''.a, USize(0))
      @gc_local_snapshot_destroy(_map_before)
      _runner.done(
        _idx, b_before and a_before and b_after and a_after,
        "b_before=" + b_before.string() + " a_before=" + a_before.string() +
        " b_after=" + b_after.string() + " a_after=" + a_after.string())
    else
      @gc_local_snapshot_destroy(_map_before)
      _runner.done(_idx, false, "unexpected match arm")
    end

actor CO11Main
  var _map_before: Pointer[None] = Pointer[None]
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    _map_before = @gc_local_snapshot(digestof this)
    trace(42, None)

  be trace(x: U32, y: None) =>
    let map_after = @gc_local(digestof this)
    let size_before = @objectmap_size(_map_before)
    let size_after = @objectmap_size(map_after)
    let ok = (size_before == 0) and (size_after == 0)
    @gc_local_snapshot_destroy(_map_before)
    _runner.done(
      _idx, ok,
      "before=" + size_before.string() + " after=" + size_after.string())

class CO12A

class CO12B
  let a: CO12A = CO12A

actor CO12Main
  var _map_before: Pointer[None] = Pointer[None]
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    trace(recover CO12B end)
    _map_before = @gc_local_snapshot(digestof this)

  be trace(b: CO12B tag) =>
    let b' = @raw_cast[CO12B ref](digestof b)
    let map_after = @gc_local(digestof this)
    let b_before = @objectmap_has_object_rc(_map_before, digestof b', USize(1))
    let a_before = @objectmap_has_object(_map_before, digestof b'.a)
    let b_after = @objectmap_has_object_rc(map_after, digestof b', USize(0))
    let a_after = @objectmap_has_object(map_after, digestof b'.a)
    @gc_local_snapshot_destroy(_map_before)
    _runner.done(
      _idx, b_before and not a_before and b_after and not a_after,
      "b_before=" + b_before.string() + " a_before=" + a_before.string() +
      " b_after=" + b_after.string() + " a_after=" + a_after.string())

class CO13A

class CO13B
  let a: CO13A = CO13A

actor CO13Main
  var _map_before: Pointer[None] = Pointer[None]
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    let b: (CO13B iso | CO13A iso) = recover CO13B end
    trace(consume b)
    _map_before = @gc_local_snapshot(digestof this)

  be trace(b: (CO13B tag | CO13A iso)) =>
    let b' = @raw_cast[CO13B ref](digestof b)
    let map_after = @gc_local(digestof this)
    let b_before = @objectmap_has_object_rc(_map_before, digestof b', USize(1))
    let a_before = @objectmap_has_object(_map_before, digestof b'.a)
    let b_after = @objectmap_has_object_rc(map_after, digestof b', USize(0))
    let a_after = @objectmap_has_object(map_after, digestof b'.a)
    @gc_local_snapshot_destroy(_map_before)
    _runner.done(
      _idx, b_before and not a_before and b_after and not a_after,
      "b_before=" + b_before.string() + " a_before=" + a_before.string() +
      " b_after=" + b_after.string() + " a_after=" + a_after.string())

class CO14A

class CO14B
  let a: CO14A = CO14A

actor CO14Main
  var _map_before: Pointer[None] = Pointer[None]
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    trace(recover CO14B end)
    _map_before = @gc_local_snapshot(digestof this)

  be trace(b: CO14B iso) =>
    let map_after = @gc_local(digestof this)
    let b_before = @objectmap_has_object_rc(_map_before, digestof b, USize(1))
    let a_before = @objectmap_has_object_rc(_map_before, digestof b.a, USize(1))
    let b_after = @objectmap_has_object_rc(map_after, digestof b, USize(0))
    let a_after = @objectmap_has_object_rc(map_after, digestof b.a, USize(0))
    @gc_local_snapshot_destroy(_map_before)
    _runner.done(
      _idx, b_before and a_before and b_after and a_after,
      "b_before=" + b_before.string() + " a_before=" + a_before.string() +
      " b_after=" + b_after.string() + " a_after=" + a_after.string())

class CO15A

class CO15B
  let a: CO15A = CO15A

actor CO15Main
  var _map_before: Pointer[None] = Pointer[None]
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    trace(recover CO15B end)
    _map_before = @gc_local_snapshot(digestof this)

  be trace(b: (CO15B tag | CO15A iso)) =>
    let b' = @raw_cast[CO15B ref](digestof b)
    let map_after = @gc_local(digestof this)
    let b_before = @objectmap_has_object_rc(_map_before, digestof b', USize(1))
    let a_before = @objectmap_has_object(_map_before, digestof b'.a)
    let b_after = @objectmap_has_object_rc(map_after, digestof b', USize(0))
    let a_after = @objectmap_has_object(map_after, digestof b'.a)
    @gc_local_snapshot_destroy(_map_before)
    _runner.done(
      _idx, b_before and not a_before and b_after and not a_after,
      "b_before=" + b_before.string() + " a_before=" + a_before.string() +
      " b_after=" + b_after.string() + " a_after=" + a_after.string())

class CO16S

trait CO16T
trait CO16U

class CO16B is CO16U
  let s: CO16S = CO16S

class CO16C is (CO16T & CO16U)
  let s: CO16S = CO16S

actor CO16Main
  var _map_before: Pointer[None] = Pointer[None]
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    let b: CO16U val = recover val CO16B end
    let c: CO16U val = recover val CO16C end
    take(b, c)
    _map_before = @gc_local_snapshot(digestof this)

  be take(b: (CO16T tag | CO16U val), c: (CO16T tag | CO16U val)) =>
    let b_ok =
      match b
      | let b': CO16B val =>
        let bb = @raw_cast[CO16B ref](digestof b')
        @objectmap_has_object_rc(_map_before, digestof bb.s, USize(1))
      else
        false
      end
    let c_ok =
      match c
      | let c': CO16C tag =>
        let cc = @raw_cast[CO16C ref](digestof c')
        not @objectmap_has_object(_map_before, digestof cc.s)
      else
        false
      end
    @gc_local_snapshot_destroy(_map_before)
    _runner.done(
      _idx, b_ok and c_ok,
      "b_ok=" + b_ok.string() + " c_ok=" + c_ok.string())
