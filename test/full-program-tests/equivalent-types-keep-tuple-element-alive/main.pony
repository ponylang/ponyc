use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()
use @pony_exitcode[None](code: I32)

// The program makes an array with one way of writing its type, and puts a boxed
// tuple in it with the other. When the garbage collector traces the array, it
// has to keep the objects under the tuple alive.

class Leaf[A]
  let text: String
  new create(n: USize) => text = recover val "payload-" + n.string() end

class Node[A]
  let leaf: Leaf[A]
  new create(n: USize) => leaf = Leaf[A](n)

primitive Make
  fun apply[A, B](n: USize): Any ref ? =>
    let made: Any ref = Array[((Node[A], USize) | None)]
    let holder = made as Array[((Node[B], USize) | None)]
    holder.push((Node[B](n), n))
    made

primitive Read
  fun apply[A](x: Any ref): String ? =>
    let holder = x as Array[((Node[A], USize) | None)]
    (let node, _) = holder(0)? as (Node[A], USize)
    node.leaf.text

actor Main
  let _held: Array[Any ref] = Array[Any ref]
  var _rounds: USize = 0

  new create(env: Env) =>
    try
      var i: USize = 0
      while i < 400 do
        _held.push(
          if (i % 2) == 0 then
            Make.apply[(U8 | None), (None | U8)](i)?
          else
            Make.apply[(None | U8), (U8 | None)](i)?
          end)
        i = i + 1
      end
    end
    churn()

  be churn() =>
    let junk = Array[String]
    var i: USize = 0
    while i < 20000 do
      junk.push(recover val "garbage-" + i.string() end)
      i = i + 1
    end
    @pony_triggergc(@pony_ctx())
    _rounds = _rounds + 1
    if _rounds < 5 then churn() else check() end

  be check() =>
    var good: USize = 0
    var i: USize = 0
    for h in _held.values() do
      try
        let text =
          if (i % 2) == 0 then
            Read.apply[(None | U8)](h)?
          else
            Read.apply[(U8 | None)](h)?
          end
        if text == ("payload-" + i.string()) then good = good + 1 end
      end
      i = i + 1
    end
    if good == 400 then @pony_exitcode(1) end
