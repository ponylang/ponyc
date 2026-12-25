use @pony_exitcode[None](code: I32)
use @pony_get_exitcode[I32]()
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

// K provides T[C iso^], and T[C iso^] and T[C iso] are one type at run time. An
// Item holds a K only as a tag, and an L as a val. The send and the receive have
// to agree on that, so that no actor frees a K, or the field of an L, that is
// still in use. If one does, the finaliser changes the exit code.
class C

primitive Freed
  fun apply() =>
    if @pony_get_exitcode() == 0 then
      @pony_exitcode(2)
    end

class val Watched
  fun _final() => Freed()

trait T[A]

class K is T[C iso^]
  fun _final() => Freed()

class L is T[C iso]
  let watched: Watched = Watched

type Item is (T[C iso] val | K tag)

actor Holder
  let _items: Array[Item] = Array[Item]

  be take(item: Item) =>
    _items.push(item)
    @pony_triggergc(@pony_ctx())

  be give_back(main: Main) =>
    for item in _items.values() do
      main.returned(item)
    end

actor Main
  let _holder: Holder = Holder
  // Both types are in the program, so they share a descriptor.
  let _eph: (T[C iso^] | None) = None
  let _items: Array[Item] = Array[Item]

  new create(env: Env) =>
    var i: U64 = 0
    while i < 100 do
      let l: L val = recover val L end
      _holder.take(l)
      let k: K val = recover val K end
      _holder.take(k)
      i = i + 1
    end
    collect(50)

  be collect(n: USize) =>
    @pony_triggergc(@pony_ctx())
    if n > 0 then collect(n - 1) else _holder.give_back(this) end

  be returned(item: Item) =>
    _items.push(item)
    @pony_triggergc(@pony_ctx())
    if _items.size() == 200 then done(50) end

  be done(n: USize) =>
    @pony_triggergc(@pony_ctx())
    if n > 0 then
      done(n - 1)
    elseif @pony_get_exitcode() == 0 then
      @pony_exitcode(1)
    end
