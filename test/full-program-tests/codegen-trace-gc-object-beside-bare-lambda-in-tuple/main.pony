use @pony_exitcode[None](code: I32)
use @pony_get_exitcode[I32]()
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

// _held holds a (@{(): None}, Any val): its first element is a bare lambda's
// function pointer, which the GC must skip, and its second is a Mark, which the
// GC must trace. If the GC skips the Mark too, it frees the Mark while the Main
// actor still holds it. The GC has to free the other Mark, which shows that it
// ran.

class Mark
  let _bit: I32
  new val create(bit: I32) => _bit = bit
  fun _final() =>
    // Main sets this bit while it holds the first Mark.
    let bits = @pony_get_exitcode()
    if (bits and 0x100) != 0 then @pony_exitcode(bits or _bit) end

actor Main
  var _held: ((Any val, Any val) | (@{(): None}, Any val) | None) = None

  new create(env: Env) =>
    let t: (@{(): None}, Any val) = (@{() => None}, Mark(1))
    _held = t
    Mark(2)
    @pony_exitcode(0x100)
    collect(3)

  be collect(n: USize) =>
    @pony_triggergc(@pony_ctx())
    if n > 0 then
      collect(n - 1)
    else
      let bits = @pony_get_exitcode()
      @pony_exitcode(if bits == 0x102 then 0 else 1 end)
      // Main has to hold the tuple until here.
      if _held is None then @pony_exitcode(2) end
    end
