// Eight string literals are in use across a call that can start a garbage
// collection. That is more than the registers that keep their value across a
// call on x86-64.

class Node
  let next: (Node | None)
  let text: String

  new create(text': String, next': (Node | None)) =>
    text = text'
    next = next'

actor Main
  new create(env: Env) =>
    run(env, env.args.size() + 2)

  fun \noinline\ run(env: Env, count: USize) =>
    let a = "a"
    let b = "bb"
    let c = "ccc"
    let d = "dddd"
    let e = "eeeee"
    let f = "ffffff"
    let g = "ggggggg"
    let h = "hhhhhhhh"
    var sum: USize = 0
    var i: USize = 0
    while i < count do
      i = i + 1
      let nodes = build(a, i)
      sum = sum + size(nodes)
      sum = sum + length(a) + length(b) + length(c) + length(d) + length(e)
        + length(f) + length(g) + length(h)
    end
    env.exitcode(sum.i32() - 6)

  fun \noinline\ build(text: String, count: USize): Node =>
    var node = Node(text, None)
    var i = count
    while i > 0 do
      i = i - 1
      node = Node(text, node)
    end
    node

  fun \noinline\ size(nodes: Node): USize =>
    var sum = nodes.text.size()
    var next = nodes.next
    while true do
      match next
      | let node: Node =>
        sum = sum + node.text.size()
        next = node.next
      | None => break
      end
    end
    sum

  fun \noinline\ length(text: String): USize =>
    text.size()
