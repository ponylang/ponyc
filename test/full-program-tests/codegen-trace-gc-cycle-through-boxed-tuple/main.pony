use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()
use @pony_exitcode[None](code: I32)

// Each Node holds a boxed (Node, U8) tuple in an Any box field, and the
// tuples link the nodes into a ring, so each mark of Main reaches every box
// through a cycle back to the first node. Main keeps only the first node.
// Every node, and every box in the ring, has to stay alive across Main's
// garbage collections.

class Placeholder

class Node
  let id: USize
  var link: Any box = Placeholder

  new create(id': USize) =>
    id = id'

actor Main
  let _first: Node
  let _count: USize = 300
  var _rounds: USize = 0

  new create(env: Env) =>
    _first = Node(0)
    var last = _first
    var i: USize = 1
    while i < _count do
      let n = Node(i)
      last.link = (n, U8(1))
      last = n
      i = i + 1
    end
    last.link = (_first, U8(1))
    churn()

  be churn() =>
    let junk = Array[Any box]
    var i: USize = 0
    while i < 20000 do
      junk.push((Node(i), U8(2)))
      i = i + 1
    end
    @pony_triggergc(@pony_ctx())
    _rounds = _rounds + 1
    if _rounds < 5 then churn() else check() end

  be check() =>
    var good: USize = 0
    var n: Node box = _first
    var i: USize = 0
    while i < _count do
      match n.link
      | (let next: Node box, let one: U8 box) =>
        if (n.id == i) and (one == 1) then good = good + 1 end
        n = next
      end
      i = i + 1
    end
    @pony_exitcode(if (good == _count) and (n is _first) then 1 else 2 end)
