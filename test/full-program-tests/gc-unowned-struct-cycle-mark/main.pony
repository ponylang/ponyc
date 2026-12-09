// An actor holds a struct from calloc whose field points back at the struct.
// The actor's collection must finish.
use @calloc[Node](n: USize, sz: USize)
use @pony_ctx[Pointer[None]]()
use @pony_triggergc[None](ctx: Pointer[None])

struct Node
  var next: NullablePointer[Node] = NullablePointer[Node].none()
  new create() => None

actor Main
  let _n: Node
  // A triggered collection runs only when the actor's heap holds something.
  let _s: String = String(64)

  new create(env: Env) =>
    _n = @calloc(1, 8)
    _n.next = NullablePointer[Node](_n)
    @pony_triggergc(@pony_ctx())
    check()

  be check() =>
    None
