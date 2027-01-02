// Matching a consumed union of an iso class and a val trait (and vice versa)
// keeps all reachable fields alive across GC cycles while held in union fields
// and after matching. The three Fallback make the program take the fallback in
// tracing, because ponyc can't compare Two with Three (below).
use @pony_exitcode[None](code: I32)
use @pony_get_exitcode[I32]()
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

class Fallback[Z]

class Mark
  fun _final() =>
    @pony_exitcode(@pony_get_exitcode() + 1)

trait T
  fun tag id(): I32 => 0

class A
  let mark: Mark

  new iso create() =>
    mark = Mark

class B is T
  let mark: Mark

  new iso create() =>
    mark = Mark

actor Receiver
  let _main: Main tag
  var _u1: (A iso | T val | None) = None
  var _u2: (A iso | T val | None) = None
  var _u3: (T iso | A val | None) = None
  var _u4: (T iso | A val | None) = None
  var _a: (A iso | None) = None
  var _t1: (T val | None) = None
  var _t2: (T iso | None) = None
  var _a2: (A val | None) = None

  new create(main: Main tag) =>
    _main = main

  be recv_a_iso(slot: U8, x: (A iso | T val)) =>
    if slot == 1 then
      _u1 = consume x
    else
      _u2 = consume x
    end

  be recv_t_iso(slot: U8, x: (T iso | A val)) =>
    if slot == 3 then
      _u3 = consume x
    else
      _u4 = consume x
    end

  be collect_union(n: USize) =>
    @pony_triggergc(@pony_ctx())

    if n > 0 then
      collect_union(n - 1)
    else
      _main.after_union(3)
    end

  be unpack() =>
    var matched: USize = 0

    match (_u1 = None)
    | let a: A iso =>
      _a = consume a
      matched = matched + 1
    | let t: T val => _t1 = t
    end

    match (_u2 = None)
    | let a: A iso => _a = consume a
    | let t: T val =>
      _t1 = t
      matched = matched + 1
    end

    match (_u3 = None)
    | let t: T iso =>
      _t2 = consume t
      matched = matched + 1
    | let a: A val => _a2 = a
    end

    match (_u4 = None)
    | let t: T iso => _t2 = consume t
    | let a: A val =>
      _a2 = a
      matched = matched + 1
    end

    collect_unpacked(3, matched)

  be collect_unpacked(n: USize, matched: USize) =>
    @pony_triggergc(@pony_ctx())

    if n > 0 then
      collect_unpacked(n - 1, matched)
    else
      _main.after_unpacked(3, matched)
    end

actor Main
  let _env: Env
  let _r: Receiver
  let _f1: Fallback[Two] = Fallback[Two]
  let _f2: Fallback[Mid] = Fallback[Mid]
  let _f3: Fallback[Three] = Fallback[Three]

  new create(env: Env) =>
    _env = env
    _r = Receiver(this)
    _r.recv_a_iso(1, A)
    _r.recv_a_iso(2, recover val B end)
    _r.recv_t_iso(3, B)
    _r.recv_t_iso(4, recover val A end)
    sender_gc(3)

  be sender_gc(n: USize) =>
    @pony_triggergc(@pony_ctx())

    if n > 0 then
      sender_gc(n - 1)
    else
      _r.collect_union(3)
    end

  be after_union(n: USize) =>
    @pony_triggergc(@pony_ctx())

    if n > 0 then
      after_union(n - 1)
    else
      _env.out.print("union freed " + @pony_get_exitcode().string())
      _r.unpack()
    end

  be after_unpacked(n: USize, matched: USize) =>
    @pony_triggergc(@pony_ctx())

    if n > 0 then
      after_unpacked(n - 1, matched)
    else
      _env.out.print("unpacked matched " + matched.string() + " freed " +
        @pony_get_exitcode().string())
      @pony_exitcode(0)
    end

// The types below have guard() because TwoGuard has an iftype guard. Without
// it, ponyc can compare all of them, and this program no longer tests types
// that ponyc can't compare.
interface TwoGuard
  fun guarded[TG: Any val](): (U8 | None)
  fun guarded[TG: Any val](): U8 iftype TG <: U8

// Two and Three are one type, but comparing them takes ponyc too many steps. It
// can compare each with Mid. A generic type with all three as its type argument
// makes the program take the fallback in tracing (takes_fallback in
// gentrace.c).
interface Mid
  fun turn(): Mid
  fun swap(): Mid
  fun guard(): TwoGuard

interface R5[V0, V1, V2, V3, V4]
  fun turn(): R5[V1, V2, V3, V4, V0]
  fun swap(): R5[V1, V0, V2, V3, V4]
  fun guard(): TwoGuard

interface R3[V0, V1, V2]
  fun turn(): R3[V1, V2, V0]
  fun swap(): R3[V1, V0, V2]
  fun guard(): TwoGuard

type Two is R5[U8, U16, U32, U64, U128]
type Three is R3[U8, U16, U32]
