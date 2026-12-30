primitive Tag

class Box
  let n: U64

  new create(n': U64) =>
    n = n'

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

  fun _run(j: Job, b: Box box): U64 => j.run(b)

actor Main
  new create(env: Env) =>
    env.out.print("global " + Calls.global().string())
    env.out.print("new_object " + Calls.new_object().string())
    // Calls every implementer, so that no call has only one possible target.
    var sum: U64 = 0
    for j in [as Job: Job1; Job2; Job3; Job4; Job5].values() do
      sum = sum + j.run(Box(1))
    end
    env.out.print("sum " + sum.string())
