use @pony_exitcode[None](code: I32)
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

// C provides T1 and U but not T2, so Main holds the C only through U tag.
// Writer has the only writable reference to the C and replaces its field
// while both actors collect garbage. A trace of the C as ref would read the
// C's field while Writer replaces it.

trait T1
trait T2
trait U

class Foo
  var n: U64 = 0

class C is (T1 & U)
  var foo: Foo = Foo

actor Writer
  let _c: C ref

  new create(c: C iso) =>
    _c = consume c

  be write(main: Main, n: USize) =>
    var i: USize = 0
    while i < 1000 do
      _c.foo = Foo
      i = i + 1
    end
    @pony_triggergc(@pony_ctx())

    if n > 0 then
      write(main, n - 1)
    else
      main.finish()
    end

actor Main
  var held: ((T1 ref & T2 ref) | U tag | None) = None

  new create(env: Env) =>
    let c: C iso = recover iso C end
    held = c
    Writer(consume c).write(this, 20)
    poll(20)

  be poll(n: USize) =>
    @pony_triggergc(@pony_ctx())

    if n > 0 then
      poll(n - 1)
    end

  be finish() =>
    @pony_exitcode(1)
