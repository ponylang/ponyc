// Regression test for ponylang/ponyc#6793. Many short-lived actors hand
// references to each other and form overlapping reference cycles. This tends
// to make the cycle detector collect a cycle while its views of other actors
// still refer to members of the cycle. The test checks only that the program
// runs to the end without crashing.
use "collections"
use "random"
use "time"

actor Node
  var _peers: Array[Node tag] = Array[Node tag]
  let _rand: Rand

  new create(seed: U64) =>
    _rand = Rand(seed)

  be add(n: Node tag) =>
    if _peers.size() < 6 then
      _peers.push(n)
    else
      try _peers(_rand.int[USize](_peers.size()))? = n end
    end

  be poke(hops: USize) =>
    if hops == 0 then return end
    try
      let a = _peers(_rand.int[USize](_peers.size()))?
      let b = _peers(_rand.int[USize](_peers.size()))?
      a.add(b)
      if _rand.int[U8](4) == 0 then _peers.delete(0)? end
      a.poke(hops - 1)
    end

actor Main
  var _wave: USize = 0
  let _rand: Rand = Rand(42)
  let _timers: Timers = Timers

  new create(env: Env) =>
    let t = Timer(Wave(this), 1_000_000, 10_000_000)
    _timers(consume t)

  be wave() =>
    _wave = _wave + 1
    let n: USize = 300
    let nodes = Array[Node tag](n)
    for i in Range[USize].till(0, n) do
      nodes.push(Node(_rand.next()))
    end
    for node in nodes.values() do
      for k in Range[USize].till(0, 4) do
        try node.add(nodes(_rand.int[USize](n))?) end
      end
    end
    for k in Range[USize].till(0, 50) do
      try nodes(_rand.int[USize](n))?.poke(20) end
    end
    if _wave >= 1000 then _timers.dispose() end

class Wave is TimerNotify
  let _m: Main
  new iso create(m: Main) => _m = m
  fun ref apply(t: Timer, c: U64): Bool => _m.wave(); true
