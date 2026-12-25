use @pony_exitcode[None](code: I32)
use @pony_get_exitcode[I32]()

// `Data` is a `Named[String iso^]` and not a `Named[String iso]`. So a `Data` in
// a `(Named[String iso] tag | Data)` is a `Data val`, and the garbage collector
// must keep the object in its field. If it frees one while the program runs,
// the finaliser changes the exit code.
trait Named[A]
  fun name(): String

class val Watched
  fun _final() =>
    if @pony_get_exitcode() == 0 then
      @pony_exitcode(2)
    end

class val Data is Named[String iso^]
  let watched: Watched = Watched
  fun name(): String => "data"

type Item is (Named[String iso] tag | Data)

actor Holder
  let _items: Array[Item] = Array[Item]

  be take(item: Item) =>
    _items.push(item)

  be check() =>
    if (_items.size() == 1000) and (@pony_get_exitcode() == 0) then
      @pony_exitcode(1)
    end

actor Main
  let _holder: Holder = Holder
  var _garbage: Array[String] = Array[String]

  new create(env: Env) =>
    var i: U64 = 0
    while i < 1000 do
      _holder.take(Data)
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
