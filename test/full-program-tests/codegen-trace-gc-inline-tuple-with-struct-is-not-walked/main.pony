use @pony_exitcode[None](code: I32)

// The holder's (Any tag, U8) member and its ((NullablePointer[S] tag, U8), U8)
// member have the same arity, so the trace tests a box held as the second
// against the first's element types too. Its first element is an inline
// (NullablePointer[S] tag, U8), which doesn't provide Any, so the trace
// through the Any tag element leaves it alone: a NullablePointer has no object
// header to read. A walk that read it would hit a trap that only a --debug
// compile has, so only a --debug compile of this test can fail.

struct S
  var x: U64 = 7

actor Receiver
  be take(x: ((Any tag, U8) | ((NullablePointer[S] tag, U8), U8) | None)) =>
    @pony_exitcode(1)

actor Main
  new create(env: Env) =>
    let np: NullablePointer[S] tag = NullablePointer[S](S)
    Receiver.take(((np, U8(1)), U8(2)))
