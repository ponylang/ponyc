struct Slot
  var p: Pointer[U8] tag = Pointer[U8]

class Pair
  let a: U64
  let b: U64

  new create(a': U64, b': U64) =>
    a = a'
    b = b'

  fun sum(): U64 =>
    a + b

class Accumulator
  var total: U64

  new \noalloc\ create(start: U64) =>
    total = start

  fun \noalloc\ ref add(x: U64) =>
    total = total + x

trait Notified
  fun \noalloc\ notify()

// A behaviour can implement a \noalloc\ function, and a call through the trait
// from a method that isn't \noalloc\ links.
actor Worker is Notified
  be \noalloc\ notify() =>
    None

  be run() =>
    _notify(this)

  fun _notify(n: Notified box) =>
    n.notify()

trait tag Sink
  be \noalloc\ put(s: String val)

// Sink's and Receiver's parameter types trace differently, so a call through
// Sink reaches a forwarding wrapper for Receiver's put.
actor Receiver is Sink
  be \noalloc\ put(s: String tag) =>
    None

actor Main
  var _count: U64 = 0

  new create(env: Env) =>
    let n = env.args.size().u64() + 3
    env.out.print(_sum(n).string())
    let acc = Accumulator(n)
    acc.add(4)
    env.out.print(acc.total.string())
    let names = ["a"; "b"]
    try
      _put(names, 0, "c")?
      env.out.print(names(0)?)
    end
    let slot: Slot ref = Slot
    env.out.print(_store(slot, slot.p).string())
    env.out.print((_addr(slot.p) == slot.p.usize()).string())
    bump(n)
    Worker.run()
    let sink: Sink = Receiver
    sink.put("x")

  be \noalloc\ bump(n: U64) =>
    _count = n

  fun \noalloc\ _sum(x: U64): U64 =>
    Pair(x, 1).sum()

  fun \noalloc\ _put(a: Array[String], i: USize, v: String) ? =>
    a(i)? = v

  fun \noalloc\ _store(s: Slot, p: Pointer[U8] tag): U32 =>
    s.p = p
    7

  fun \noalloc\ _addr(p: Pointer[U8] tag): USize =>
    p.usize()
