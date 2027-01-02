use @pony_exitcode[None](code: I32)
use @pony_get_exitcode[I32]()
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

// Rec refers to itself. A Rec[X iso] and a Rec[X iso^] are different types, so
// a K isn't a T[Rec[X iso]]. The array holds the K only as a tag, and the
// garbage collector must not follow its fields. It has to keep what the L
// holds. The number is the set of the bits of the marks that were freed. The
// three G make the program take the fallback in tracing.
class X

class Mark
  let _bit: I32

  new create(bit: I32) =>
    _bit = bit

  fun _final() =>
    @pony_exitcode(@pony_get_exitcode() or _bit)

class G[A]
class Many[A: #any*]
type Rec[A: #any*] is (A | Many[Rec[A]])
trait T[A: #any*]

class K is T[Rec[X iso^]]
  let mark: Mark = Mark(1)

class L is T[Rec[X iso]]
  let mark: Mark = Mark(2)

actor Main
  let _env: Env
  let _a: G[Two] = G[Two]
  let _b: G[Mid] = G[Mid]
  let _c: G[Three] = G[Three]
  let _array: Array[(T[Rec[X iso]] ref | K tag)] = _array.create()

  new create(env: Env) =>
    _env = env
    _array.push(K)
    _array.push(L)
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
