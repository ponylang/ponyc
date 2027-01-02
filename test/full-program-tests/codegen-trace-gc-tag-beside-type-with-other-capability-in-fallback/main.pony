// The three G make the program take the fallback in tracing, because ponyc
// can't compare Two with Three (below). The trace must not follow the fields of
// a Box[(X iso | None)] tag because of the Box[(X trn | None)] ref beside it.
// The number is the set of the bits of the marks that were freed: those of
// the two objects held as tag.
use @pony_exitcode[None](code: I32)
use @pony_get_exitcode[I32]()
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

class X

class Mark
  let _bit: I32

  new create(bit: I32) =>
    _bit = bit

  fun _final() =>
    @pony_exitcode(@pony_get_exitcode() or _bit)

class G[A]

class Box[A: Any #any]
  let mark: Mark

  new create(bit: I32) =>
    mark = Mark(bit)

type Held is (Box[(X iso | None)] tag | Box[(X trn | None)] ref)

actor Main
  let _env: Env
  let _a: G[Two] = G[Two]
  let _b: G[Mid] = G[Mid]
  let _c: G[Three] = G[Three]
  let _plain: Array[Held] = _plain.create()
  let _tuple: Array[((None, Held) | None)] = _tuple.create()

  new create(env: Env) =>
    _env = env
    _plain.push(Box[(X iso | None)](1))
    _plain.push(Box[(X trn | None)](2))
    _tuple.push((None, Box[(X iso | None)](4)))
    _tuple.push((None, Box[(X trn | None)](8)))
    collect(3)

  be collect(n: USize) =>
    @pony_triggergc(@pony_ctx())

    if n > 0 then
      collect(n - 1)
    else
      _env.out.print("freed " + @pony_get_exitcode().string())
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
