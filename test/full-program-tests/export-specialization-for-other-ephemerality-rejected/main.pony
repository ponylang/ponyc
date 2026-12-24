// The program uses each type with String iso and with String iso^. The compiled
// program has one method for both, but C can't call the two in the same way. For
// ForVal and ForBox, the guard selects methods with different types in C. For
// Partial, one of the methods is partial. Either and Give have one declaration,
// but its union is one tuple type if both tuples have a String iso, and two types
// if one has a String iso^.
class Cell[A: Any #any, B: Any #any]

primitive ForVal[A: Any #any]
  fun box select(): Any val => None
  fun box select(): U64 iftype A <: Cell[String iso, this->String ref] ref => 5

class ForBox[A: Any #any]
  fun box select(): Any val => None
  fun box select(): U8 iftype A <: Cell[String iso, this->String ref] ref => 5

primitive Either[A: Any #any, B: Any #any]
  fun box take(first: U8, x: (A | B)): U8 => 1

primitive Give[A: Any #any, B: Any #any]
  fun box give(): (A | B) => give()

primitive Partial[A: Any #any]
  fun box try_get(): U8 ? => error
  fun box try_get(): U8 iftype A <: Cell[String iso, String val] ref => 5

type \c_api\ ExportedVal is ForVal[Cell[String iso, String val] ref]
type \c_api\ ExportedBox is ForBox[Cell[String iso, String box] ref]
type \c_api\ ExportedEither is Either[(String iso, U8), (String iso^, U8)]
type \c_api\ ExportedGive is Give[(String iso, U8), (String iso^, U8)]
type \c_api\ ExportedPartial is Partial[Cell[String iso, String val] ref]

primitive Generic
  fun for_val[A: Any #any](): Any val =>
    ForVal[Cell[A^, String val] ref].select()

  fun for_box[A: Any #any](): Any val =>
    ForBox[Cell[A^, String box] ref].select()

actor Main
  new create(env: Env) =>
    Generic.for_val[String iso]()
    Generic.for_box[String iso]()
    try Partial[Cell[String iso^, String val] ref].try_get()? end
    let s = recover iso String end
    Either[(String iso, U8), (String iso, U8)].take(1, (consume s, 1))
    Give[(String iso, U8), (String iso, U8)].give()
