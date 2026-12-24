use @pony_exitcode[None](code: I32)
use @call_same_specialization[U64]()
use @call_same_types[U64]()
use @call_equivalent[U64]()
use @call_nothing[None]()

// The program uses Selected with String iso and with String iso^. The compiled
// program has one method for both, and the function in C has the same types for
// both. So the methods can be exported.
class Cell[A: Any #any]

primitive Selected[A: Any #any, B: Any #any]
  fun box same_specialization(): Any val => None
  fun box same_specialization(): U64
    iftype B <: Cell[this->String ref] ref
  =>
    5

  fun box same_types(): U64 => 6
  fun box same_types(): U64 iftype A <: Cell[String iso] ref => 6

// The compiled method returns a pointer for None too.
primitive Nothing[A: Any #any]
  fun box nothing(): Any val => None
  fun box nothing(): None iftype A <: Cell[String iso] ref => None

type \c_api\ ExportedNothing is Nothing[Cell[String iso] ref]

interface val First
  fun number(a: U64): U64

interface val Second
  fun number(b: U64): U64

primitive Seven is First
  fun number(a: U64): U64 => 7

// Without the `^`, the union is two ways to write one tuple type. The compiled
// function takes a pointer for that too.
primitive Union[A: Any #any, B: Any #any]
  fun number(x: (A | B)): U64 => 8

type \c_api\ ExportedUnion is Union[(First, String iso), (Second, String iso^)]

type \c_api\ Exported is Selected[Cell[String iso] ref, Cell[String val] ref]

actor Main
  new create(env: Env) =>
    Union[(First, String iso), (Second, String iso)]
      .number((Seven, recover String end))
    Nothing[Cell[String iso^] ref].nothing()
    @call_nothing()
    let other = Selected[Cell[String iso^] ref, Cell[String val] ref]

    if other.same_types() != 6 then
      @pony_exitcode(1)
    elseif @call_same_types() != 6 then
      @pony_exitcode(2)
    elseif @call_same_specialization() != 5 then
      @pony_exitcode(3)
    elseif @call_equivalent() != 8 then
      @pony_exitcode(4)
    end
