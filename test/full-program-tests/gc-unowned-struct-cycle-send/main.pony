// An actor sends another actor a struct from calloc whose field points back at
// the struct. Tracing the message, when it is sent and when it is received,
// must finish.
use @calloc[Node](n: USize, sz: USize)

struct Node
  var next: NullablePointer[Node] = NullablePointer[Node].none()
  new create() => None

actor Receiver
  be take(n: Node val) =>
    None

actor Main
  new create(env: Env) =>
    let n: Node val = recover
      let n': Node ref = @calloc(1, 8)
      n'.next = NullablePointer[Node](n')
      n'
    end
    Receiver.take(n)
