use "lib:codegen-trace-additional"

use @gc_local[Pointer[None]](target: Pointer[None])
use @gc_local_snapshot[Pointer[None]](target: Pointer[None])
use @gc_local_snapshot_destroy[None](obj_map: Pointer[None])
use @objectmap_has_object[Bool](obj_map: Pointer[None], address: Pointer[None])
use @objectmap_has_object_rc[Bool](
  obj_map: Pointer[None], address: Pointer[None], rc: USize)
use @objectmap_is_immutable[Bool](
  obj_map: Pointer[None], address: Pointer[None])

trait CT01U

class CT01CU is CT01U
  let s: String = recover val String .> append("payload") end

actor CT01Receiver
  be take(main: CT01Main, x: (CT01U iso | CT01U val | None)) =>
    match consume x
    | let c: CT01CU val => main.check(c.s)
    else
      main.fail("unexpected match arm")
    end

actor CT01Main
  var _map_before: Pointer[None] = Pointer[None]
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    let c: CT01CU val = recover val CT01CU end
    CT01Receiver.take(this, c)
    _map_before = @gc_local_snapshot(digestof this)

  be check(s: String val) =>
    let sent = @objectmap_has_object_rc(_map_before, digestof s, USize(1))
    @gc_local_snapshot_destroy(_map_before)
    _runner.done(_idx, sent, "s not in objectmap with rc 1")

  be fail(msg: String) =>
    @gc_local_snapshot_destroy(_map_before)
    _runner.done(_idx, false, msg)

// Do not normalize the intersection order: CT02H writes (CT02E1 & CT02E2)
// and (CT02E2 & CT02E1) to exercise equivalent type arguments.
trait CT02E1
trait CT02E2

class CT02D

class CT02Bar

struct CT02G[A]
  var d: CT02D = CT02D

  new create() =>
    None

type CT02H is (
  (CT02G[(CT02E1 & CT02E2)] tag, CT02Bar ref) |
  (CT02G[(CT02E2 & CT02E1)] iso, CT02Bar val) |
  None)

class CT02Hold
  var x: CT02H

  new create(x': CT02H) =>
    x = consume x'

actor CT02Recv
  be take(h: CT02Hold iso) => None
  be sync(runner: _Runner, idx: USize, ok: Bool, detail: String) =>
    runner.done(idx, ok, detail)

actor CT02Main
  new create(runner: _Runner, idx: USize) =>
    (let h: CT02Hold iso, let g: USize, let gd: USize) = recover
      let g': CT02G[(CT02E2 & CT02E1)] iso =
        recover iso CT02G[(CT02E2 & CT02E1)] end
      let ga = digestof g'
      let gda = digestof g'.d
      (CT02Hold((consume g', recover val CT02Bar end)), ga, gda)
    end
    let recv = CT02Recv
    recv.take(consume h)
    let map = @gc_local(digestof this)
    let has_g = @objectmap_has_object(map, g)
    let has_gd = @objectmap_has_object(map, gd)
    recv.sync(
      runner, idx, has_g and not has_gd,
      "has_g=" + has_g.string() + " has_gd=" + has_gd.string())

trait CT03T
trait CT03U

class CT03D

class CT03B is CT03U

class CT03C is (CT03T & CT03U)
  var d: CT03D = CT03D

actor CT03Recv
  be recv(m: ((CT03T iso!, U32) | (CT03U val, U32))) => None
  be sync(runner: _Runner, idx: USize, ok: Bool, detail: String) =>
    runner.done(idx, ok, detail)

actor CT03Main
  new create(runner: _Runner, idx: USize) =>
    let map = @gc_local(digestof this)
    let r = CT03Recv
    let b: CT03B val = recover val CT03B end
    r.recv((b, U32(1)))
    let b_has = @objectmap_has_object(map, digestof b)
    let b_imm = @objectmap_is_immutable(map, digestof b)
    let b_ok = b_has and b_imm

    let c: CT03C val = recover val CT03C end
    r.recv((c, U32(2)))
    let c_has = @objectmap_has_object(map, digestof c)
    let c_imm = @objectmap_is_immutable(map, digestof c)
    let cd_has = @objectmap_has_object(map, digestof c.d)
    let c_ok = c_has and not c_imm and not cd_has

    r.sync(
      runner, idx, b_ok and c_ok,
      "b_has=" + b_has.string() + " b_imm=" + b_imm.string() +
      " c_has=" + c_has.string() + " c_imm=" + c_imm.string() +
      " cd_has=" + cd_has.string())

class CT04D

struct CT04P
  var d: CT04D = CT04D

  new create() =>
    None

type CT04NP is NullablePointer[NullablePointer[CT04P box] iso]

class CT04Hold
  var x: ((CT04NP val, U32) | (CT04NP ref, U32) | None) = None

actor CT04Recv
  be take(h: CT04Hold iso) => None
  be sync(runner: _Runner, idx: USize, ok: Bool, detail: String) =>
    runner.done(idx, ok, detail)

actor CT04Main
  new create(runner: _Runner, idx: USize) =>
    (let h: CT04Hold iso, let p: USize, let pd: USize) = recover
      (let inner: NullablePointer[CT04P box] iso, let p': USize, let pd': USize)
        = recover
          let q: CT04P ref = CT04P
          (NullablePointer[CT04P box](q), digestof q, digestof q.d)
        end
      let h': CT04Hold ref = CT04Hold
      h'.x = (CT04NP(consume inner), U32(7))
      (h', p', pd')
    end
    let recv = CT04Recv
    recv.take(consume h)
    let map = @gc_local(digestof this)
    let has_p = @objectmap_has_object(map, p)
    let p_imm = @objectmap_is_immutable(map, p)
    let has_pd = @objectmap_has_object(map, pd)
    recv.sync(
      runner, idx, has_p and not p_imm and has_pd,
      "has_p=" + has_p.string() + " p_imm=" + p_imm.string() +
      " has_pd=" + has_pd.string())

class CT05D

struct CT05S
  var d: CT05D = CT05D

  new create() =>
    None

class CT05Hold
  var x: ((NullablePointer[CT05S ref] val, U32) |
    (NullablePointer[CT05S ref] ref, U32) | None) = None

actor CT05Recv
  be take(h: CT05Hold iso) => None
  be sync(runner: _Runner, idx: USize, ok: Bool, detail: String) =>
    runner.done(idx, ok, detail)

actor CT05Main
  new create(runner: _Runner, idx: USize) =>
    (let h: CT05Hold iso, let s: USize, let sd: USize) = recover
      let s': CT05S ref = CT05S
      let h': CT05Hold ref = CT05Hold
      h'.x = (NullablePointer[CT05S ref](s'), U32(7))
      (h', digestof s', digestof s'.d)
    end
    let recv = CT05Recv
    recv.take(consume h)
    let map = @gc_local(digestof this)
    let has_s = @objectmap_has_object(map, s)
    let s_imm = @objectmap_is_immutable(map, s)
    let has_sd = @objectmap_has_object(map, sd)
    recv.sync(
      runner, idx, has_s and not s_imm and has_sd,
      "has_s=" + has_s.string() + " s_imm=" + s_imm.string() +
      " has_sd=" + has_sd.string())

class CT06D

class CT06Foo
  var d: CT06D = CT06D

type CT06H is (((CT06Foo ref, U8), U8) | ((CT06Foo ref, U8), U16))

class CT06Hold
  var x: CT06H

  new create(x': CT06H) =>
    x = x'

actor CT06Recv
  be take(h: CT06Hold iso) => None
  be sync(runner: _Runner, idx: USize, ok: Bool, detail: String) =>
    runner.done(idx, ok, detail)

actor CT06Main
  new create(runner: _Runner, idx: USize) =>
    (let h: CT06Hold iso, let foo: USize, let d: USize) = recover
      let f: CT06Foo ref = CT06Foo
      (CT06Hold(((f, U8(1)), U16(2))), digestof f, digestof f.d)
    end
    let recv = CT06Recv
    recv.take(consume h)
    let map = @gc_local(digestof this)
    let has_foo = @objectmap_has_object(map, foo)
    let foo_imm = @objectmap_is_immutable(map, foo)
    let has_d = @objectmap_has_object(map, d)
    recv.sync(
      runner, idx, has_foo and not foo_imm and has_d,
      "has_foo=" + has_foo.string() + " foo_imm=" + foo_imm.string() +
      " has_d=" + has_d.string())

trait CT07U
trait CT07T

class CT07D

class CT07B is CT07U
  var d: CT07D = CT07D

class CT07C is (CT07T & CT07U)
  var d: CT07D = CT07D

class CT07Hold
  var x: ((CT07U trn!, U32) | (CT07T tag, U32))

  new create(x': (CT07B ref, U32)) =>
    x = x'

  new from_c(x': (CT07C ref, U32)) =>
    x = x'

actor CT07Recv
  be take(h: CT07Hold iso) => None
  be sync(runner: _Runner, idx: USize, ok: Bool, detail: String) =>
    runner.done(idx, ok, detail)

actor CT07Main
  new create(runner: _Runner, idx: USize) =>
    let recv = CT07Recv
    (let h: CT07Hold iso, let b: USize, let bd: USize) = recover
      let b': CT07B ref = CT07B
      (CT07Hold((b', U32(7))), digestof b', digestof b'.d)
    end
    recv.take(consume h)
    let map = @gc_local(digestof this)
    let b_has = @objectmap_has_object(map, b)
    let b_imm = @objectmap_is_immutable(map, b)
    let bd_has = @objectmap_has_object(map, bd)
    let b_mutable = b_has and not b_imm and bd_has

    (let h2: CT07Hold iso, let c: USize, let cd: USize) = recover
      let c': CT07C ref = CT07C
      (CT07Hold.from_c((c', U32(8))), digestof c', digestof c'.d)
    end
    recv.take(consume h2)
    let c_has = @objectmap_has_object(map, c)
    let c_imm = @objectmap_is_immutable(map, c)
    let cd_has = @objectmap_has_object(map, cd)
    let c_opaque = c_has and not c_imm and not cd_has

    recv.sync(
      runner, idx, b_mutable and c_opaque,
      "b_has=" + b_has.string() + " b_imm=" + b_imm.string() +
      " bd_has=" + bd_has.string() + " c_has=" + c_has.string() +
      " c_imm=" + c_imm.string() + " cd_has=" + cd_has.string())

class CT08D

class CT08Foo
  var d: CT08D = CT08D

class CT08Bar

type CT08P is (CT08Foo ref, U8)

class CT08Hold
  var x: (CT08P | CT08Bar val)
  let foo: USize
  let d: USize

  new create() =>
    let f: CT08Foo ref = CT08Foo
    foo = digestof f
    d = digestof f.d
    x = (f, U8(1))

actor CT08Recv
  be recv(h: CT08Hold iso) => None
  be sync(runner: _Runner, idx: USize, ok: Bool, detail: String) =>
    runner.done(idx, ok, detail)

actor CT08Main
  new create(runner: _Runner, idx: USize) =>
    let h: CT08Hold iso = recover iso CT08Hold end
    let foo = h.foo
    let d = h.d
    let r = CT08Recv
    r.recv(consume h)
    let map = @gc_local(digestof this)
    let has_foo = @objectmap_has_object(map, foo)
    let foo_imm = @objectmap_is_immutable(map, foo)
    let has_d = @objectmap_has_object(map, d)
    r.sync(
      runner, idx, has_foo and not foo_imm and has_d,
      "has_foo=" + has_foo.string() + " foo_imm=" + foo_imm.string() +
      " has_d=" + has_d.string())

trait CT09T1
trait CT09T2
trait CT09U

class CT09D

class CT09C is (CT09T1 & CT09U)
  var d: CT09D = CT09D

class CT09Foo

type CT09H is (((CT09T1 ref & CT09T2 ref), U32) | (CT09U tag, U32) | None)

type CT09HFoo is (
  ((CT09T1 ref & CT09T2 ref), CT09Foo ref) | (CT09U tag, CT09Foo val) | None)

class CT09Hold
  var x: CT09H

  new create(x': CT09H) =>
    x = consume x'

class CT09HoldFoo
  var x: CT09HFoo

  new create(x': CT09HFoo) =>
    x = consume x'

actor CT09Recv
  be take(h: CT09Hold iso) => None
  be take_foo(h: CT09HoldFoo iso) => None
  be sync(runner: _Runner, idx: USize, ok: Bool, detail: String) =>
    runner.done(idx, ok, detail)

actor CT09Main
  new create(runner: _Runner, idx: USize) =>
    let recv = CT09Recv
    (let h: CT09Hold iso, let c: USize, let cd: USize) = recover
      let c': CT09C ref = CT09C
      (CT09Hold((c', U32(1))), digestof c', digestof c'.d)
    end
    recv.take(consume h)
    let map = @gc_local(digestof this)
    let c_has = @objectmap_has_object(map, c)
    let c_imm = @objectmap_is_immutable(map, c)
    let cd_has = @objectmap_has_object(map, cd)
    let c_opaque = c_has and not c_imm and not cd_has

    let foo: CT09Foo val = recover val CT09Foo end
    let h2: CT09HoldFoo iso = recover CT09HoldFoo((CT09C, foo)) end
    recv.take_foo(consume h2)
    let foo_has = @objectmap_has_object(map, digestof foo)
    let foo_imm = @objectmap_is_immutable(map, digestof foo)
    let foo_immutable = foo_has and foo_imm

    recv.sync(
      runner, idx, c_opaque and foo_immutable,
      "c_has=" + c_has.string() + " c_imm=" + c_imm.string() +
      " cd_has=" + cd_has.string() + " foo_has=" + foo_has.string() +
      " foo_imm=" + foo_imm.string())

// Do not normalize the intersection order: CT10H and CT10Main write
// (CT10E1 & CT10E2) and (CT10E2 & CT10E1) to exercise equivalent type
// arguments.
trait CT10E1
trait CT10E2

class CT10D

class CT10Pair[A]
  var d: CT10D = CT10D

class CT10K

type CT10H is ((CT10Pair[(CT10E1 & CT10E2)] iso, U8) | (CT10K val, U8))

class CT10Hold
  var x: CT10H

  new create(x': CT10H) =>
    x = consume x'

actor CT10Recv
  be take(h: CT10Hold iso) => None
  be sync(runner: _Runner, idx: USize, ok: Bool, detail: String) =>
    runner.done(idx, ok, detail)

actor CT10Main
  new create(runner: _Runner, idx: USize) =>
    (let h: CT10Hold iso, let p: USize, let d: USize) = recover
      let p': CT10Pair[(CT10E2 & CT10E1)] iso =
        recover iso CT10Pair[(CT10E2 & CT10E1)] end
      let pa = digestof p'
      let pd = digestof p'.d
      (CT10Hold((consume p', U8(1))), pa, pd)
    end
    let recv = CT10Recv
    recv.take(consume h)
    let map = @gc_local(digestof this)
    let has_p = @objectmap_has_object(map, p)
    let p_imm = @objectmap_is_immutable(map, p)
    let has_d = @objectmap_has_object(map, d)
    recv.sync(
      runner, idx, has_p and not p_imm and has_d,
      "has_p=" + has_p.string() + " p_imm=" + p_imm.string() +
      " has_d=" + has_d.string())

class CT11Foo

struct CT11Bar
  let f: CT11Foo = CT11Foo

class CT11WrapBar
  let s: CT11Bar = CT11Bar

actor CT11Main
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    trace(recover CT11WrapBar end)

  be trace(w: CT11WrapBar iso) =>
    let x = consume ref w
    let map = @gc_local(digestof this)
    let has_s = @objectmap_has_object(map, digestof x.s)
    let has_f = @objectmap_has_object_rc(map, digestof x.s.f, USize(0))
    _runner.done(
      _idx, has_s and has_f,
      "has_s=" + has_s.string() + " has_f=" + has_f.string())

class CT12A

actor CT12Main
  var _map_before: Pointer[None] = Pointer[None]
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    trace((recover CT12A end, recover CT12A end))
    _map_before = @gc_local_snapshot(digestof this)

  be trace(t: (CT12A iso, CT12A iso)) =>
    let map_after = @gc_local(digestof this)
    let t1_before =
      @objectmap_has_object_rc(_map_before, digestof t._1, USize(1))
    let t2_before =
      @objectmap_has_object_rc(_map_before, digestof t._2, USize(1))
    let t1_after = @objectmap_has_object_rc(map_after, digestof t._1, USize(0))
    let t2_after = @objectmap_has_object_rc(map_after, digestof t._2, USize(0))
    @gc_local_snapshot_destroy(_map_before)
    _runner.done(
      _idx, t1_before and t2_before and t1_after and t2_after,
      "t1=" + t1_before.string() + "/" + t1_after.string() +
      " t2=" + t2_before.string() + "/" + t2_after.string())

class val CT13Leaf
  let value: U32
  new val create(value': U32) => value = value'

actor CT13Main
  var _sent: Bool = false
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    let a = CT13Leaf(1)
    let b = CT13Leaf(2)
    let a_tag: CT13Leaf tag = a
    let b_tag: CT13Leaf tag = b
    receive(a_tag, a, b, b_tag)
    _sent = _counted(a, USize(1)) and _counted(b, USize(1))

  fun _counted(leaf: CT13Leaf tag, count: USize): Bool =>
    let map = @gc_local(digestof this)
    @objectmap_has_object_rc(map, digestof leaf, count) and
      @objectmap_is_immutable(map, digestof leaf)

  be receive(
    a_tag: CT13Leaf tag,
    a: CT13Leaf val,
    b: CT13Leaf val,
    b_tag: CT13Leaf tag)
  =>
    let a_same = a_tag is a
    let b_same = b_tag is b
    let a_after = _counted(a, USize(0))
    let b_after = _counted(b, USize(0))
    _runner.done(
      _idx, _sent and a_same and b_same and a_after and b_after,
      "sent=" + _sent.string() + " a_same=" + a_same.string() +
      " b_same=" + b_same.string() + " a_after=" + a_after.string() +
      " b_after=" + b_after.string())

class CT14A

class CT14B
  let a: CT14A = CT14A

actor CT14Main
  var _map_before: Pointer[None] = Pointer[None]
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    let b: CT14B iso = recover CT14B end
    let t: CT14B tag = b
    trace(t, consume b, t)
    _map_before = @gc_local_snapshot(digestof this)

  // Keep t and t2 around b so GC traces a tag first in either trace direction.
  be trace(t: CT14B tag, b: CT14B iso, t2: CT14B tag) =>
    let map_after = @gc_local(digestof this)
    let b_before = @objectmap_has_object_rc(_map_before, digestof b, USize(1))
    let b_imm = @objectmap_is_immutable(_map_before, digestof b)
    let a_before = @objectmap_has_object_rc(_map_before, digestof b.a, USize(1))
    let b_after = @objectmap_has_object_rc(map_after, digestof b, USize(0))
    let a_after = @objectmap_has_object_rc(map_after, digestof b.a, USize(0))
    @gc_local_snapshot_destroy(_map_before)
    _runner.done(
      _idx, b_before and not b_imm and a_before and b_after and a_after,
      "b_before=" + b_before.string() + " b_imm=" + b_imm.string() +
      " a_before=" + a_before.string() + " b_after=" + b_after.string() +
      " a_after=" + a_after.string())

class CT15A

class CT15B
  let a: CT15A = CT15A
  // GC traces a val CT15B's fields because this field can reference an actor.
  let actor_field: (CT15Main | None) = None

actor CT15Main
  var _map_before: Pointer[None] = Pointer[None]
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    let b: CT15B val = recover CT15B end
    trace(b, b, b)
    _map_before = @gc_local_snapshot(digestof this)

  // Keep t and t2 around b so GC traces a tag first in either trace direction.
  be trace(t: CT15B tag, b: CT15B val, t2: CT15B tag) =>
    let map_after = @gc_local(digestof this)
    let b_before = @objectmap_has_object_rc(_map_before, digestof b, USize(1))
    let b_imm = @objectmap_is_immutable(_map_before, digestof b)
    let a_before = @objectmap_has_object_rc(_map_before, digestof b.a, USize(1))
    let b_after = @objectmap_has_object_rc(map_after, digestof b, USize(0))
    let a_after = @objectmap_has_object_rc(map_after, digestof b.a, USize(0))
    @gc_local_snapshot_destroy(_map_before)
    _runner.done(
      _idx, b_before and b_imm and a_before and b_after and a_after,
      "b_before=" + b_before.string() + " b_imm=" + b_imm.string() +
      " a_before=" + a_before.string() + " b_after=" + b_after.string() +
      " a_after=" + a_after.string())
