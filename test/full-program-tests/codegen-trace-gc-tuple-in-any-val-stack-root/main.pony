use "lib:codegen-trace-additional"

use @gc_heap_next_gc[USize](target: Main)
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()
use @pony_exitcode[None](code: I32)

// Only the local x, an Any val, holds a boxed (E, U64) while a loop in the
// same behaviour allocates. The pony_triggergc call in the loop's first
// iteration makes the loop's next poll collect, and that collection traces x
// as a stack root. The box's descriptor has no trace function, so only the
// root's trace, which walks the box's elements, keeps the E and the String
// in its field alive while the loop allocates more strings.

class val E
  let text: String
  new val create(n: U64) => text = recover val "payload-" + n.string() end

actor Main
  var _junk: String = ""

  new create(env: Env) =>
    run(7)

  be run(n: U64) =>
    let x: Any val = (E(n), n)
    var i: U64 = 0
    while i < 4 do
      var k: U64 = 0
      while k < 2000 do
        _junk = recover val "garbage-" + k.string() end
        k = k + 1
      end
      if i == 0 then @pony_triggergc(@pony_ctx()) end
      i = i + 1
    end

    // pony_triggergc sets the heap's next-GC threshold to 0, and a collection
    // in the loop raises it.
    let gc_ran = @gc_heap_next_gc(this) != 0
    match x
    | (let e: E, let m: U64) =>
      if gc_ran and (m == n) and (e.text == ("payload-" + n.string())) then
        @pony_exitcode(1)
      end
    end
