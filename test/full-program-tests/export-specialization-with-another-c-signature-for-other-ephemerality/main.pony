// The program uses each type with String iso and with String iso^. C calls the
// methods of the two in different ways: for ForVal and ForBox, the guard
// selects methods with different types in C, and for Partial, one of the
// methods is partial. The two types have their own methods, so the program can
// export the ones for String iso.
class Cell[A: Any #any*, B: Any #any]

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
    let for_val =
      match Generic.for_val[String iso]() | None => true else false end
    let for_box =
      match Generic.for_box[String iso]() | None => true else false end
    let partial =
      try
        Partial[Cell[String iso^, String val] ref].try_get()?
        false
      else
        true
      end
    env.out.print(for_val.string() + " " + for_box.string() + " " +
      partial.string())
