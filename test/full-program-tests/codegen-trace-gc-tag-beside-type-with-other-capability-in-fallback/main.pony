// The two G make the program take the fallback in tracing (takes_fallback in
// gentrace.c). There, a trace also accepts types that differ from a member in a
// ^ or a `!`. That must not make it follow the fields of a Box[(X iso | None)]
// tag because of the Box[(X trn | None)] ref beside it. The number is the set of
// the bits of the marks that were freed: those of the two objects held as tag.
use @pony_exitcode[None](code: I32)
use @pony_get_exitcode[I32]()
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

class X

class Mark
  let _bit: I32

  new create(bit: I32) =>
    _bit = bit

  fun _final() =>
    @pony_exitcode(@pony_get_exitcode() or _bit)

class G[A]

class Box[A: Any #any]
  let mark: Mark

  new create(bit: I32) =>
    mark = Mark(bit)

type Held is (Box[(X iso | None)] tag | Box[(X trn | None)] ref)

actor Main
  let _env: Env
  let _a: G[X iso] = G[X iso]
  let _b: G[X iso^] = G[X iso^]
  let _plain: Array[Held] = _plain.create()
  let _tuple: Array[((None, Held) | None)] = _tuple.create()

  new create(env: Env) =>
    _env = env
    _plain.push(Box[(X iso | None)](1))
    _plain.push(Box[(X trn | None)](2))
    _tuple.push((None, Box[(X iso | None)](4)))
    _tuple.push((None, Box[(X trn | None)](8)))
    collect(3)

  be collect(n: USize) =>
    @pony_triggergc(@pony_ctx())

    if n > 0 then
      collect(n - 1)
    else
      _env.out.print("freed " + @pony_get_exitcode().string())
      @pony_exitcode(0)
    end
