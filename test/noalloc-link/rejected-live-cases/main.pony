// Like accepted-dead-cases, but one of the values that the `if` can give, that
// the field can have, or that a loop gives in its next iteration, runs the case
// that keeps an object.

class Box
  let n: U64

  new create(n': U64) =>
    n = n'

class Wrap
  var item: (U32 | Box box)

  new create(i: (U32 | Box box)) =>
    item = i

class Keep
  let _list: Array[Box box] = Array[Box box]

  fun ref apply(b: Box box): U64 =>
    _list.push(b)
    _list.size().u64() + 100

primitive Keeper
  fun \noinline\ apply(b: Box box): U64 => Keep(b)

trait Adds
  fun add(b: Box box): U64

class AddsField is Adds
  let n: U64

  new create(n': U64) =>
    n = n'

  fun add(b: Box box): U64 => n + b.n

class AddsNothing is Adds
  fun \noinline\ add(b: Box box): U64 => Keeper(b)

primitive Calls
  fun \noalloc\ live_trait(c: Bool): U64 =>
    var k: (Adds box | Box box) = AddsNothing
    if c then k = AddsField(2) end
    pick_trait(k, Box(20))

  fun \noalloc\ live_number(c: Bool): U64 =>
    pick_type(if c then Box(1) else U8(2) end, Box(20), Box(30))

  fun \noalloc\ live_field(c: Bool): U64 =>
    var w = Wrap(Box(1))
    if c then w = Wrap(U32(2)) end
    let arg = Box(20)
    pick_number(w.item, arg)

  fun \noalloc\ live_store(c: Bool): U64 =>
    let w1 = Wrap(Box(1))
    let w = if c then Wrap(Box(2)) else w1 end
    w1.item = U32(3)
    let arg = Box(20)
    pick_number(w.item, arg)

  fun \noalloc\ live_next(count: U64): U64 =>
    var k: (U32 | Box box) = Box(1)
    var sum: U64 = 0
    var i: U64 = 0
    while i < count do
      sum = sum + pick_number(k, Box(i))
      k = U32(3)
      i = i + 1
    end
    sum

  fun pick_number(k: (U32 | Box box), arg: Box box): U64 =>
    match \exhaustive\ k
    | let u: U32 => Keeper(arg)
    | let b: Box box => b.n + arg.n
    end

  fun pick_trait(k: (Adds box | Box box), arg: Box box): U64 =>
    match \exhaustive\ k
    | let a: Adds box => a.add(arg)
    | let b: Box box => b.n + arg.n
    end

  fun pick_type(k: (U32 | U8 | Box box), arg: Box box, arg2: Box box): U64 =>
    match \exhaustive\ k
    | let u: U8 => Keeper(arg)
    | let u: U32 => u.u64() + arg2.n
    | let b: Box box => b.n + arg.n + arg2.n
    end

actor Main
  new create(env: Env) =>
    let c = env.args.size() > 100
    env.out.print((Calls.live_trait(c) + Calls.live_number(c) +
      Calls.live_field(c) + Calls.live_store(c) + Calls.live_next(3)).string())
