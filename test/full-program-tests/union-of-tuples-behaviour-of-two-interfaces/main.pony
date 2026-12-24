use "lib:codegen-trace-additional"

use @gc_local[Pointer[None]](target: Main box)
use @objectmap_has_object[Bool](obj_map: Pointer[None], obj: Any tag)
use @objectmap_has_object_rc[Bool](
  obj_map: Pointer[None],
  obj: Any tag,
  rc: USize)

// Two interfaces have a behaviour whose parameter is a union of tuples that is
// stored in place, as the same tuple, so an actor has one dispatch case for
// both. In First, the C beside a None is a val, and in Second it can be a tag.
// If a send traced the message as its own union, and the dispatch case as the
// other one, the C's field would still have a reference from the message after
// it was received. In the second pair of interfaces, the union is in a box.

class val S

class val C
  let s: S = S
  new val create() => None

primitive P1
primitive P2

type First is (((P1 | P2 | None), C val) | (P1, C tag))
type Second is (((P1 | P2 | None), C val) | (None, C tag))

interface tag TakesFirst
  be take(t: First)

interface tag TakesSecond
  be take(t: Second)

interface tag TakesFirstInBox
  be take_box(t: ((First, U8) | None))

interface tag TakesSecondInBox
  be take_box(t: ((Second, U8) | None))

actor Main
  let _out: OutStream
  let _cs: Array[C] = [C; C; C; C]

  new create(env: Env) =>
    _out = env.out
    let first: TakesFirst = this
    let second: TakesSecond = this
    let first_in_box: TakesFirstInBox = this
    let second_in_box: TakesSecondInBox = this

    try
      first.take((None, _cs(0)?))
      second.take((None, _cs(1)?))
      first_in_box.take_box(((None, _cs(2)?), 1))
      second_in_box.take_box(((None, _cs(3)?), 1))
    end
    check()

  be take(t: ((P1 | P2 | None), C tag)) => None

  be take_box(t: ((((P1 | P2 | None), C tag), U8) | None)) => None

  be check() =>
    for c in _cs.values() do
      _out.print(is_zero(c).string() + " " + is_zero(c.s).string())
    end

  fun is_zero(obj: Any tag): Bool =>
    let map = @gc_local(this)
    (not @objectmap_has_object(map, obj)) or
      @objectmap_has_object_rc(map, obj, 0)
