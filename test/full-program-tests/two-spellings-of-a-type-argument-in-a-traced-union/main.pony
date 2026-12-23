// `Data` is a `Named[String iso^]` and not a `Named[String iso]`. So a `Data` in
// a `(Named[String iso] tag | Data)` is a `Data val`, and the garbage collector
// must keep the object in its field.
trait Named[A]
  fun name(): String

class val Data is Named[String iso^]
  let text: String
  new val create(n: U64) => text = "data-" + n.string()
  fun name(): String => "data"

type Item is (Named[String iso] tag | Data)

actor Holder
  let _env: Env
  let _items: Array[Item] = Array[Item]

  new create(env: Env) =>
    _env = env

  be take(item: Item) =>
    _items.push(item)

  be check() =>
    var lost: U64 = 0
    for (i, item) in _items.pairs() do
      match item
      | let d: Data =>
        if d.text != ("data-" + i.string()) then lost = lost + 1 end
      else
        lost = lost + 1
      end
    end
    _env.out.print("lost " + lost.string() + " of " + _items.size().string())

actor Main
  let _holder: Holder
  var _garbage: Array[String] = Array[String]

  new create(env: Env) =>
    _holder = Holder(env)
    var i: U64 = 0
    while i < 1000 do
      _holder.take(Data(i))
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
