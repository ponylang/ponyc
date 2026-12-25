// A tuple element whose type is a union of tuples is a boxed tuple, if no tuple
// in the union includes the others. Sending the tuple to a behaviour whose
// parameter has a tuple in that element unboxes the element.
primitive Make
  fun union(): ((U8, String val) | (U8, Array[U8] val)) =>
    (1, "a")

type _Union is ((U8, String val) | (U8, Array[U8] val))
type _Param is (U8, Any val)

primitive MakeAlias
  fun apply(): _Union => (2, "b")

actor Receiver
  let _out: OutStream

  new create(out: OutStream) =>
    _out = out

  be take(t: (U8, (U8, Any val))) =>
    _out.print("nested " + t._1.string() + " " + t._2._1.string())

  be take_alias(t: (U8, _Param)) =>
    _out.print("nested alias " + t._1.string() + " " + t._2._1.string())

actor Main
  new create(env: Env) =>
    let r = Receiver(env.out)
    r.take((U8(9), Make.union()))
    r.take_alias((U8(8), MakeAlias()))
