use @pony_exitcode[None](code: I32)
use @pony_get_exitcode[I32]()
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

// Main uses Fallback with types that ponyc can't compare (Two and Three below),
// so the program takes the fallback in tracing. The program takes a K out of a
// From1 with a match, and stores it as a To1. If the garbage collector frees
// the fields of the K while it's in a From1, the trace of a To1 must not follow
// them. Each of the first two checks stores one K as a From1 and one as a To1.
// Each check prints what the collector did with the fields of its two objects.

class X

class Mark
  let _bit: I32
  new create(bit: I32) => _bit = bit
  fun _final() => @pony_exitcode(@pony_get_exitcode() or _bit)

trait U[A: #any*]

class K[A: #any*] is U[A]
  let _mark: Mark
  new create(bit: I32) => _mark = Mark(bit)

type To1 is (K[X iso^] ref | K[X iso] box | U[X iso] tag)
type From1 is (K[X iso] tag | U[X iso] box)

// An L is both A1 and A2, so the compiler rejects a match that takes an L out
// of a Held as box. So no code can read the fields of the L.
trait A1
trait A2

class L is (A1 & A2)
  let _mark: Mark
  new create(bit: I32) => _mark = Mark(bit)

class Both is (A1 & A2)

type Held is (L box | (A1 tag & A2 tag))

actor Main
  let _env: Env
  let _from1: Array[From1] = _from1.create()
  let _to1: Array[To1] = _to1.create()
  let _from1_in_tuple: Array[((None, From1) | None)] = _from1_in_tuple.create()
  let _to1_in_tuple: Array[((None, To1) | (U8, To1))] = _to1_in_tuple.create()
  let _held: Array[Held] = _held.create()
  let _held_in_tuple: Array[((None, Held) | None)] = _held_in_tuple.create()

  new create(env: Env) =>
    _env = env
    Fallback[Two]
    Fallback[Mid]
    Fallback[Three]
    _from1.push(K[X iso](1))
    _to1.push(K[X iso](2))
    _from1_in_tuple.push((None, K[X iso](4)))
    _to1_in_tuple.push((None, K[X iso](8)))
    _held.push(Both)
    _held.push(L(16))
    _held_in_tuple.push((None, L(32)))
    collect(3)

  be collect(n: USize) =>
    @pony_triggergc(@pony_ctx())
    if n > 0 then collect(n - 1) else check() end

  fun ref check() =>
    let freed = @pony_get_exitcode()
    @pony_exitcode(0)
    print("a plain value", freed, 0)
    print("a tuple", freed, 2)
    print("beside an intersection", freed, 4)

    // Each of these compiles, so each From1 really can become a To1.
    for x in _from1.values() do
      match x | let k: To1 => _to1.push(k) end
    end
    for x in _from1_in_tuple.values() do
      match x | (let _: None, let k: To1) => _to1_in_tuple.push((None, k)) end
    end
    _env.out.print("moved " + (_to1.size() + _to1_in_tuple.size()).string())
    _from1.clear()
    _from1_in_tuple.clear()
    after_move(3)

  be after_move(n: USize) =>
    @pony_triggergc(@pony_ctx())
    if n > 0 then
      after_move(n - 1)
    else
      @pony_exitcode(0)
      _env.out.print("done")
    end

  // The two objects of a check have the bits 1 and 2, shifted by `shift`. In
  // the last check, the first is in a Held, and the second in a tuple with one.
  fun print(name: String, freed: I32, shift: I32) =>
    let from = (freed and (I32(1) << shift.u32())) != 0
    let to = (freed and (I32(2) << shift.u32())) != 0
    _env.out.print(name + ": " +
      if from then "freed" else "kept" end + " and " +
      if to then "freed" else "kept" end)

class Fallback[A]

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
