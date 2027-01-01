// In each \noalloc\ method, a match has a case that can't run, and only that
// case keeps an object. To find that out, the linker has to follow each value
// that an `if` can give, or look at what is stored in a field. In `new_object`,
// the value is always one new object.
//
// The last check, "looped", isn't about a case that can't run: it prints a
// wrong number if a load of a field gives the value of an earlier iteration.

class Box
  let n: U64

  new create(n': U64) =>
    n = n'

class Wrap
  let item: (U32 | Box box)

  new create(i: (U32 | Box box)) =>
    item = i

class Cell
  var n: U64 = 0

  fun \noinline\ ref bump(): U64 =>
    n = n + 1
    n

class Slot
  var item: Box

  new create(i: Box) =>
    item = i

  new looped(other: Slot, x': Box, y': Box, count: Cell, result: Cell) =>
    // `item` has no value before the loop, and each iteration changes it. `s`
    // can be `this`, set in the iteration before.
    var s = other
    var x = x'
    var y = y'
    var n: U64 = 0
    repeat
      item = x
      n = count.bump()
      result.n = (result.n * 10) + s.item.n
      s = if (n % 3) == 1 then other else this end
      x = y = x
    until n >= 9 end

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
  fun \noalloc\ new_object(): U64 => pick_number(Box(3), Box(20))

  fun \noalloc\ trait_call(c: Bool): U64 =>
    var k: (Adds box | Box box) = Box(1)
    if c then k = AddsField(2) end
    pick_trait(k, Box(20))

  fun \noalloc\ other_number(c: Bool): U64 =>
    pick_type(if c then Box(1) else U32(2) end, Box(20), Box(30))

  fun \noalloc\ unknown_number(c: Bool, n: U32): U64 =>
    pick_type(if c then Box(1) else n end, Box(20), Box(30))

  fun \noalloc\ field(c: Bool): U64 =>
    var w = Wrap(Box(1))
    if c then w = Wrap(Box(2)) end
    let arg = Box(20)
    pick_number(w.item, arg)

  fun \noalloc\ field_in_loop(count: U64): U64 =>
    var sum: U64 = 0
    var i: U64 = 0
    while i < count do
      let w = if (i % 2) == 0 then Wrap(Box(i)) else Wrap(Box(i * 10)) end
      let arg = Box(i)
      sum = sum + pick_number(w.item, arg)
      i = i + 1
    end
    sum

  fun \noinline\ looped(other: Box, x: Box, y: Box, count: Cell,
    result: Cell)
  =>
    Slot.looped(Slot(other), x, y, count, result)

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
    let no = env.args.size() > 100
    let n = env.args.size().u32() + 6
    env.out.print("new_object " + Calls.new_object().string())
    env.out.print("trait_call " + Calls.trait_call(no).string() + " " +
      Calls.trait_call(not no).string())
    env.out.print("other_number " + Calls.other_number(no).string() + " " +
      Calls.other_number(not no).string())
    env.out.print("unknown_number " + Calls.unknown_number(no, n).string() +
      " " + Calls.unknown_number(not no, n).string())
    env.out.print("field " + Calls.field(no).string() + " " +
      Calls.field(not no).string())
    env.out.print("field_in_loop " + Calls.field_in_loop(4).string())
    env.out.print("kept " + Calls.pick_number(U32(1), Box(1)).string() + " " +
      Calls.pick_trait(AddsNothing, Box(1)).string() + " " +
      Calls.pick_type(U8(1), Box(1), Box(1)).string())
    let result: Cell ref = Cell
    let count: Cell ref = Cell
    Calls.looped(Box(3), Box(1), Box(2), count, result)
    env.out.print("looped " + result.n.string())
