use @pony_exitcode[None](code: I32)
use @pony_get_exitcode[I32]()

// `Named[String iso]` and `Named[String iso^]` are one type at run time, so a
// `Data` can also be the `Named[String iso] tag` of an `Unreadable`. No match
// can take it out as anything but a tag, so Holder's trace must not follow its
// field, and garbage collection frees what the field holds. The tag member of a
// `Readable` can't hold a `Data`, so there the trace has to follow the field.
//
// The finaliser of each `Watched` sets a bit, so the output says which ones
// were freed: 1 for `Unreadable`, 2 for `Readable`. The finalisers for
// `Readable` run when the program ends, so the exit code is 2.
//
// Use `Named[String iso^]` only after `is` in `Data`. A field or a variable of
// that type would make the program take the fallback in tracing
// (takes_fallback in gentrace.c).
trait Named[A]
  fun name(): String

class val Watched
  let _bit: I32
  new val create(bit: I32) => _bit = bit
  fun _final() => @pony_exitcode(@pony_get_exitcode() or _bit)

class val Data is Named[String iso^]
  let watched: Watched
  new val create(bit: I32) => watched = Watched(bit)
  fun name(): String => "data"

class Other

type Unreadable is (Named[String iso] tag | Data)
type Readable is (Other tag | Data)

actor Holder
  let _env: Env
  let _unreadable: Array[Unreadable] = _unreadable.create()
  let _readable: Array[Readable] = _readable.create()

  new create(env: Env) =>
    _env = env

  be take(unreadable: Unreadable, readable: Readable) =>
    _unreadable.push(unreadable)
    _readable.push(readable)

  be check() =>
    let freed = @pony_get_exitcode()
    @pony_exitcode(0)
    _env.out.print(_unreadable.size().string() + " " +
      _readable.size().string() + " freed " + freed.string())

actor Main
  let _holder: Holder
  var _garbage: Array[String] = Array[String]

  new create(env: Env) =>
    _holder = Holder(env)
    var i: U64 = 0
    while i < 1000 do
      _holder.take(Data(1), Data(2))
      i = i + 1
    end
    make_garbage(100)

  be make_garbage(rounds: U64) =>
    _garbage = Array[String]
    var i: U64 = 0
    while i < 2000 do
      _garbage.push("garbage-" + i.string())
      i = i + 1
    end
    if rounds > 0 then make_garbage(rounds - 1) else _holder.check() end
