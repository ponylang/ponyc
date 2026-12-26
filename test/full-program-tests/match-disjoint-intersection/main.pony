use "lib:codegen-trace-additional"

use @gc_local[Pointer[None]](target: Main)
use @objectmap_has_object[Bool](map: Pointer[None], address: USize)
use @objectmap_is_immutable[Bool](map: Pointer[None], address: USize)
use @pony_exitcode[None](code: I32)

// Tests matches where a disjoint intersection member rules out one union
// alternative (#8847, #7831, #7991, #7847). Fallback GC tracing marks
// Payload iso mutable in ((T1 tag & T2 tag) | Payload iso) and keeps
// Shared iso (which provides T1 & T2) opaque in
// ((T1 tag & T2 tag) | Shared iso).

class G[A: #any*]

interface LoopI
  fun ref next(): LoopI
  fun box id(): U64

trait E
  fun other(): U8 => 0

class D
  fun other(): U8 => 0

class C
  let _id: U64

  new iso create(id': U64) =>
    _id = id'

  fun ref next(): LoopI => this
  fun box id(): U64 => _id

class EObj is E
  fun other(): U8 => 1

primitive N

trait T1
  fun t1(): U8 => 1

trait T2
  fun t2(): U8 => 2

class BOnly is T2

class Both is (T1 & T2)
  fun t1(): U8 => 10
  fun t2(): U8 => 20

class Foo

interface NonEmpty
  fun tag tag_id(): U64

class val Bar is NonEmpty
  fun tag tag_id(): U64 => 77

class Inner

class Payload is T1
  var inner: Inner = Inner

class Shared is (T1 & T2)
  var inner: Inner = Inner

actor Receiver
  be recv_payload(item: ((T1 tag & T2 tag) | Payload iso)) =>
    match consume item
    | let p: Payload iso =>
      p.inner = recover iso Inner end
    end

  be recv_shared(item: ((T1 tag & T2 tag) | Shared iso)) =>
    None

actor Main
  new create(env: Env) =>
    @pony_exitcode(2)
    // Instantiate G with type arguments differing only in ephemerality so
    // tracing uses the fallback probed path.
    G[String iso]
    G[String iso^]

    let ok_sync =
      _check_pattern_isect(recover iso D end, false) and
      _check_pattern_isect(recover iso D end, true) and
      _check_operand_isect(recover iso EObj end, false) and
      _check_operand_isect(recover iso EObj end, true) and
      _check_tag_isect_union(recover iso Payload end, true) and
      _check_tag_isect_union(Shared, false) and
      _check_union_vs_isect(Both, true) and
      _check_union_vs_isect(recover val BOnly end, false) and
      _check_tuple_vs_isect(Bar, true) and
      _check_tuple_vs_isect((Foo, true), false)

    let p: Payload iso = recover iso Payload end
    let p_addr = digestof p
    let p_inner_addr = digestof p.inner

    let s: Shared iso = recover iso Shared end
    let s_addr = digestof s
    let s_inner_addr = digestof s.inner

    let receiver = Receiver
    receiver.recv_payload(consume p)
    receiver.recv_shared(consume s)

    let map = @gc_local(this)
    let ok_payload =
      @objectmap_has_object(map, p_addr) and
      (not @objectmap_is_immutable(map, p_addr)) and
      @objectmap_has_object(map, p_inner_addr)
    let ok_shared =
      @objectmap_has_object(map, s_addr) and
      (not @objectmap_has_object(map, s_inner_addr))

    @pony_exitcode(if ok_sync and ok_payload and ok_shared then 0 else 1 end)

  fun _check_pattern_isect(d: D iso, pick_d: Bool): Bool =>
    match (if pick_d then d else C(42) end)
    | let t: (Any iso & LoopI iso) => (not pick_d) and (t.id() == 42)
    else
      pick_d
    end

  fun _check_operand_isect(e: (Any iso & E iso), pick_e: Bool): Bool =>
    match (if pick_e then e else (N, C(99)) end)
    | (let a: N tag, let c: LoopI iso) => (not pick_e) and (c.id() == 99)
    else
      pick_e
    end

  fun _check_tag_isect_union(
    v: ((T1 tag & T2 tag) | Payload iso),
    expect_hit: Bool)
    : Bool
  =>
    match consume v
    | let p: Payload iso => expect_hit and (p.t1() == 1)
    else
      not expect_hit
    end

  fun _check_union_vs_isect(x: (Both ref | BOnly val), expect_hit: Bool): Bool
  =>
    match x
    | let y: (T1 ref & T2 ref) => expect_hit and ((y.t1() + y.t2()) == 30)
    else
      not expect_hit
    end

  fun _check_tuple_vs_isect(x: ((Foo ref, Bool) | Bar val), expect_hit: Bool)
    : Bool
  =>
    match x
    | let a: (Any val & NonEmpty val) => expect_hit and (a.tag_id() == 77)
    else
      not expect_hit
    end
