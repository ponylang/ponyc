use "lib:codegen-trace-additional"

use @gc_heap_next_gc[USize](target: Main)
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()
use @pony_exitcode[None](code: I32)

// Each level of a tree is a boxed tuple whose two elements are the same box
// one level down, so 40 levels are 40 boxes but 2^40 paths. Main sends the
// tree as an Any val and as an Any tag, and keeps a tree built from ref
// elements in a Keeper field of type Any ref across a garbage collection.
// The work of a trace grows with the number of boxes. A trace that followed
// every path would make 2^40 visits and run into the tester's time limit.

class E
  let text: String = "leaf"

class Keeper
  var x: Any ref
  new create(x': Any ref) => x = x'

actor Recv
  be take_val(x: Any val) => None
  be take_tag(x: Any tag) => None

actor Main
  let _keeper: Keeper

  new create(env: Env) =>
    var v: Any val = recover val E end
    var r: Any ref = E
    var i: USize = 0
    while i < 40 do
      v = (v, v)
      r = (r, r)
      i = i + 1
    end
    let recv = Recv
    recv.take_val(v)
    recv.take_tag(v)
    _keeper = Keeper(r)
    @pony_triggergc(@pony_ctx())
    check()

  be check() =>
    // pony_triggergc sets the heap's next-GC threshold to 0, and the GC that
    // runs after the previous behaviour raises it.
    let gc_ran = @gc_heap_next_gc(this) != 0
    var x: Any ref = _keeper.x
    var depth: USize = 0
    while true do
      match x
      | (let left: Any ref, let right: Any ref) =>
        if left isnt right then break end
        x = left
        depth = depth + 1
      else
        break
      end
    end
    match x
    | let e: E =>
      if gc_ran and (depth == 40) and (e.text == "leaf") then
        @pony_exitcode(1)
      end
    end
