use "lib:codegen-trace-additional"

use @gc_local[Pointer[None]](target: Main)
use @objectmap_has_object[Bool](map: Pointer[None], address: USize)
use @objectmap_is_immutable[Bool](map: Pointer[None], address: USize)

// G is used with types that ponyc can't compare (Two and Three below), so the
// program takes the fallback in tracing. Main sends a Hold iso whose field
// holds a (C ref, U8) as a ((Foo tag, U8) | Any box | Bar tag). Only the Any
// box member holds that tuple, and the field's trace walks its elements as
// mutable, so Main's object map holds the C, as not immutable, and the D in the
// C's field. Main also sends a (E val, U64) as a plain Any val, whose send
// walks the box, so Main's object map holds the E as immutable.

class G[A]

class D

class Foo

class Bar

class C
  var d: D = D

class val E

class Hold
  var x: ((Foo tag, U8) | Any box | Bar tag)
  let c: USize
  let d: USize

  new create() =>
    let c': C ref = C
    c = digestof c'
    d = digestof c'.d
    x = (c', U8(2))

actor Recv
  be recv(h: Hold iso) => None
  be take(x: Any val) => None

actor Main
  new create(env: Env) =>
    G[Two]
    G[Mid]
    G[Three]
    let h: Hold iso = recover iso Hold end
    let c = h.c
    let d = h.d
    let e: E = E
    let r = Recv
    r.recv(consume h)
    r.take((e, U64(1)))
    let map = @gc_local(this)

    if @objectmap_has_object(map, c) and
      not @objectmap_is_immutable(map, c) and
      @objectmap_has_object(map, d) and
      @objectmap_has_object(map, digestof e) and
      @objectmap_is_immutable(map, digestof e)
    then
      env.exitcode(1)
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
