primitive Tag

class Box
  let n: U64

  new create(n': U64) =>
    n = n'

class Outer
  let pad: U64 = 1
  embed inner: Box

  new create(n: U64) =>
    inner = Box(n)

trait val Job
  fun run(b: Box box): U64

primitive Job1 is Job
  fun run(b: Box box): U64 => b.n + 1

primitive Job2 is Job
  fun run(b: Box box): U64 => b.n + 2

primitive Job3 is Job
  fun run(b: Box box): U64 => b.n + 3

primitive Job4 is Job
  fun run(b: Box box): U64 => b.n + 4

primitive Job5 is Job
  fun run(b: Box box): U64 => Box(b.n + 5).n

primitive Calls
  fun \noalloc\ global(): U64 => _by_tag(Tag)

  fun \noalloc\ new_object(): U64 => _by_box(Box(3))

  fun _by_tag(k: (U32 | Tag)): U64 =>
    let j: Job =
      match \exhaustive\ k
      | let u: U32 => Job2
      | let t: Tag => Job1
      end
    _run(j, Box(10))

  fun _by_box(k: (U32 | Box box)): U64 =>
    let j: Job =
      match \exhaustive\ k
      | let u: U32 => Job2
      | let b: Box box => Job3
      end
    _run(j, Box(10))

  fun \noalloc\ last_case(): U64 => _by_last_case(Box(3), Box(20))

  fun _by_last_case(k: (U32 | U64 | String box | Box box), arg: Box box): U64 =>
    let j: Job =
      match \exhaustive\ k
      | let u: U32 => Job2
      | let w: U64 => Job1
      | let s: String box => Job4
      | let b: Box box => Job3
      end
    _run(j, arg)

  fun \noalloc\ embedded(): U64 => _by_class(Outer(3).inner, Box(30))

  fun \noalloc\ either(c: Bool): U64 =>
    _by_last_case(if c then Box(3) else Box(4) end, Box(20))

  fun \noalloc\ either_type(c: Bool): U64 =>
    _by_class(if c then Box(3) else Outer(4).inner end, Box(30))

  fun _by_class(k: (String box | Outer box | Box box), arg: Box box): U64 =>
    let j: Job =
      match \exhaustive\ k
      | let s: String box => Job4
      | let o: Outer box => Job1
      | let b: Box box => Job3
      end
    _run(j, arg)

  fun _run(j: Job, b: Box box): U64 => j.run(b)

actor Main
  new create(env: Env) =>
    env.out.print("global " + Calls.global().string())
    env.out.print("new_object " + Calls.new_object().string())
    env.out.print("last_case " + Calls.last_case().string())
    env.out.print("embedded " + Calls.embedded().string())
    let no = env.args.size() > 100
    env.out.print("either " + Calls.either(no).string() + " " +
      Calls.either(not no).string())
    env.out.print("either_type " + Calls.either_type(no).string() + " " +
      Calls.either_type(not no).string())
    // Calls every implementer, so that no call has only one possible target.
    var sum: U64 = 0
    for j in [as Job: Job1; Job2; Job3; Job4; Job5].values() do
      sum = sum + j.run(Box(1))
    end
    env.out.print("sum " + sum.string())
