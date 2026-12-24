// A value whose type is a union of tuples is a boxed tuple, if no tuple in the
// union includes the others. Sending it to a behaviour that takes a tuple
// unboxes it.
primitive Make
  fun union(first: Bool): ((U8, String val) | (U8, Array[U8] val)) =>
    if first then (1, "a") else (2, recover val Array[U8] end) end

primitive P1
  fun string(): String => "P1"

primitive P2
  fun string(): String => "P2"

type _Union is ((U8, String val) | (U8, Array[U8] val))
type _Param is (U8, Any val)

primitive MakeAlias
  fun apply(): _Union => (4, "d")

primitive MakeWidened
  // The cast boxes the U8 or U16 into the parameter's union element.
  fun apply(): ((U8, String val) | (U16, String val)) => (U16(5), "e")

primitive MakeNumber
  // The cast boxes the U32 into the parameter's Any val element.
  fun apply(): ((U8, U32) | (U8, String val)) => (6, U32(7))

primitive MakePrimitive
  fun apply(): ((U8, P1) | (U8, P2)) =>
    (3, P2)

actor Receiver
  let _out: OutStream

  new create(out: OutStream) =>
    _out = out

  be take(t: (U8, Any val)) =>
    _out.print("union " + t._1.string())

  be take_alias(t: _Param) =>
    _out.print("alias " + t._1.string())

  be take_widened(t: ((U8 | U16), String val)) =>
    _out.print("widened " + t._1.string() + t._2)

  // Nothing in this tuple needs tracing.
  be take_primitive(t: (U8, (P1 | P2))) =>
    _out.print("primitive " + t._1.string() + " " + t._2.string())

actor Main
  new create(env: Env) =>
    let r = Receiver(env.out)
    r.take(Make.union(true))
    r.take(Make.union(false))
    r.take_alias(MakeAlias())
    r.take(MakeAlias())
    r.take_widened(MakeWidened())
    r.take(MakeNumber())
    r.take_primitive(MakePrimitive())
