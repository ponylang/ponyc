// The program uses each type with String iso and with String iso^. The compiled
// program has one method for both, but C can't call the two in the same way.
// For ForVal and ForBox, the guard selects methods with different types in C.
// For Partial, one of the methods is partial.
class Cell[A: Any #any, B: Any #any]

primitive ForVal[A: Any #any]
  fun box select(): Any val => None
  fun box select(): U64 iftype A <: Cell[String iso, this->String ref] ref => 5

class ForBox[A: Any #any]
  fun box select(): Any val => None
  fun box select(): U8 iftype A <: Cell[String iso, this->String ref] ref => 5

primitive Partial[A: Any #any]
  fun box try_get(): U8 ? => error
  fun box try_get(): U8 iftype A <: Cell[String iso, String val] ref => 5

type \c_api\ ExportedVal is ForVal[Cell[String iso, String val] ref]
type \c_api\ ExportedBox is ForBox[Cell[String iso, String box] ref]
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
