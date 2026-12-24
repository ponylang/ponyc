// Pointer and NullablePointer are structs, so a boxed tuple's descriptor
// tells whether the tuple holds one.
struct S
  var x: U64 = 7

actor Main
  new create(env: Env) =>
    env.out.print(pointer(("abc".cpointer(), 1)))
    env.out.print(pointer(None))
    env.out.print(nullable((NullablePointer[S](S), 1)))
    env.out.print(nullable((NullablePointer[S].none(), 1)))
    env.out.print(nullable(None))

  fun pointer(x: ((Pointer[U8] tag, U8) | None)): String =>
    match x
    | (let p: Pointer[U8] tag, let n: U8) => "pointer " + p.is_null().string()
    else
      "None"
    end

  fun nullable(x: ((NullablePointer[S] ref, U16) | None)): String =>
    match x
    | (let p: NullablePointer[S] ref, let n: U16) =>
      try "nullable " + p()?.x.string() else "null" end
    else
      "None"
    end
