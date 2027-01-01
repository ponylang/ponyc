// Each \noalloc\ method matches on a value that comes from a branch or a loop,
// and passes a second object. Code that keeps the second object never runs.

class Box
  let n: U64

  new create(n': U64) =>
    n = n'

class Outer
  let pad: U64 = 1
  embed inner: Box

  new create(n: U64) =>
    inner = Box(n)

trait Marked
  fun mark(): U64

class HasMark is Marked
  fun mark(): U64 => 9

trait Adds
  fun add(b: Box box): U64

class AddsField is Adds
  let n: U64

  new create(n': U64) =>
    n = n'

  fun add(b: Box box): U64 => n + b.n

class AddsNothing is Adds
  fun \noinline\ add(b: Box box): U64 => Keeper(b)

class Keeper
  let _boxes: Array[Box box] = Array[Box box]

  fun ref apply(b: Box box): U64 =>
    _boxes.push(b)
    _boxes.size().u64() + 100

trait val Job
  fun run(b: Box box): U64

primitive Keeps is Job
  fun \noinline\ run(b: Box box): U64 => Keeper(b)

primitive AddsTwo is Job
  fun run(b: Box box): U64 => b.n + 2

primitive AddsThree is Job
  fun run(b: Box box): U64 => b.n + 3

primitive Calls
  fun \noalloc\ either(c: Bool): U64 =>
    _by_box(if c then Box(1) else Box(2) end, Box(20))

  fun \noalloc\ embedded(c: Bool): U64 =>
    _by_box(if c then Outer(1).inner else Outer(2).inner end, Box(21))

  fun \noalloc\ mixed(c: Bool): U64 =>
    _by_box(if c then Box(1) else Outer(2).inner end, Box(20))

  fun \noalloc\ after_branch(c: Bool): U64 =>
    _by_box((if c then Outer(1) else Outer(2) end).inner, Box(21))

  fun \noalloc\ in_loop(count: U64): U64 =>
    var b = Box(0)
    var i: U64 = 0
    var sum: U64 = 0

    while i < count do
      sum = sum + _by_box(b, Box(i))
      b = Box(i)
      i = i + 1
    end

    sum

  fun \noalloc\ string(c: Bool): U64 =>
    _by_string(if c then "a" else "bc" end, Box(20))

  fun \noalloc\ two_types(c: Bool): U64 =>
    _by_type(if c then Box(1) else Outer(2) end, Box(20))

  fun \noalloc\ other_traits(c: Bool): U64 =>
    by_trait(if c then Box(1) else Outer(2) end, Box(20))

  fun \noalloc\ virtual_call(c: Bool): U64 =>
    add(if c then AddsField(1) else AddsField(2) end, Box(20))

  fun \noalloc\ number(c: Bool): U64 =>
    _by_number(if c then Box(1) else U32(2) end, Box(20))

  fun \noalloc\ number_or_trait(c: Bool): U64 =>
    _by_number_or_trait(if c then Box(1) else U32(2) end, Box(20))

  fun _by_number_or_trait(k: (Marked box | U32 | Box box), arg: Box box): U64 =>
    match \exhaustive\ k
    | let m: Marked box => Keeps.run(arg)
    | let u: U32 => u.u64()
    | let b: Box box => b.n + arg.n
    end

  fun _by_number(k: (U32 | String box | Box box), arg: Box box): U64 =>
    match \exhaustive\ k
    | let u: U32 => u.u64()
    | let s: String box => Keeps.run(arg)
    | let b: Box box => b.n + arg.n
    end

  fun by_trait(k: (Marked box | Outer box | Box box), arg: Box box): U64 =>
    match \exhaustive\ k
    | let m: Marked box => Keeps.run(arg)
    | let o: Outer box => o.inner.n + arg.n
    | let b: Box box => b.n + arg.n
    end

  fun add(k: (U32 | Adds box), arg: Box box): U64 =>
    match \exhaustive\ k
    | let u: U32 => Keeps.run(arg)
    | let a: Adds box => a.add(arg)
    end

  fun _by_box(k: (U32 | String box | Box box), arg: Box box): U64 =>
    let j: Job =
      match \exhaustive\ k
      | let u: U32 => Keeps
      | let s: String box => Keeps
      | let b: Box box => AddsThree
      end
    j.run(arg)

  fun _by_string(k: (U32 | String box | Box box), arg: Box box): U64 =>
    let j: Job =
      match \exhaustive\ k
      | let u: U32 => Keeps
      | let b: Box box => Keeps
      | let s: String box => AddsThree
      end
    j.run(arg)

  fun _by_type(k: (U32 | Outer box | Box box), arg: Box box): U64 =>
    let j: Job =
      match \exhaustive\ k
      | let u: U32 => Keeps
      | let o: Outer box => AddsTwo
      | let b: Box box => AddsThree
      end
    j.run(arg)

  fun kept(k: (U32 | String box | Box box)): U64 => _by_box(k, Box(1))

actor Main
  new create(env: Env) =>
    let no = env.args.size() > 100
    env.out.print("either " + Calls.either(no).string() + " " +
      Calls.either(not no).string())
    env.out.print("embedded " + Calls.embedded(no).string() + " " +
      Calls.embedded(not no).string())
    env.out.print("mixed " + Calls.mixed(no).string() + " " +
      Calls.mixed(not no).string())
    env.out.print("after_branch " + Calls.after_branch(no).string() + " " +
      Calls.after_branch(not no).string())
    env.out.print("string " + Calls.string(no).string() + " " +
      Calls.string(not no).string())
    env.out.print("two_types " + Calls.two_types(no).string() + " " +
      Calls.two_types(not no).string())
    env.out.print("other_traits " + Calls.other_traits(no).string() + " " +
      Calls.other_traits(not no).string())
    env.out.print("virtual_call " + Calls.virtual_call(no).string() + " " +
      Calls.virtual_call(not no).string())
    env.out.print("number " + Calls.number(no).string() + " " +
      Calls.number(not no).string())
    env.out.print("number_or_trait " + Calls.number_or_trait(no).string() +
      " " + Calls.number_or_trait(not no).string())
    env.out.print("in_loop " + Calls.in_loop(4).string())
    env.out.print("kept " + Calls.kept(U32(3)).string() + " " +
      Calls.kept("a").string() + " " +
      Calls.by_trait(HasMark, Box(1)).string() + " " +
      Calls.add(AddsNothing, Box(1)).string())
