// In the calls from \noalloc\ methods, each match has a case that can't run. In
// pick_number, only that case keeps an object. ThinLTO makes a copy of Big.run
// for the call in known_target. Big.run can't have an object on the heap in the
// copy either.

use "lib"

class Box
  let n: U64

  new create(n': U64) =>
    n = n'

primitive Keeper
  fun \noinline\ apply(b: Box box): U64 =>
    let list = Array[Box box]
    list.push(b)
    list.size().u64() + 100

// There are more than four types, so that ponyc calls run through the vtable.
trait Runs
  fun run(x: U64): U64

class Big is Runs
  let n: U64

  new create(n': U64) =>
    n = n'

  fun run(x: U64): U64 => Calls.pick_number(Box(x), Box(20)) + Triple(x) + n

primitive Small1 is Runs
  fun run(x: U64): U64 => x

primitive Small2 is Runs
  fun run(x: U64): U64 => x + 1

primitive Small3 is Runs
  fun run(x: U64): U64 => x + 2

primitive Small4 is Runs
  fun run(x: U64): U64 => x + 3

primitive Small5 is Runs
  fun run(x: U64): U64 => x + 4

primitive Calls
  fun \noalloc\ known_target(x: U64): U64 => run(receiver(Box(x)), x)

  fun \noalloc\ virtual_target(r: Runs box, x: U64): U64 => run(r, x)

  fun receiver(k: (U32 | Box box)): Runs box =>
    match \exhaustive\ k
    | let u: U32 => Small1
    | let b: Box box => Big(b.n)
    end

  fun run(r: Runs box, x: U64): U64 => r.run(x)

  fun pick_number(k: (U32 | Box box), arg: Box box): U64 =>
    match \exhaustive\ k
    | let u: U32 => Keeper(arg)
    | let b: Box box => b.n + arg.n
    end

actor Main
  new create(env: Env) =>
    let x = env.args.size().u64()
    let all: Array[Runs box] = [Big(1); Small1; Small2; Small3; Small4; Small5]
    for r in all.values() do
      env.out.print("virtual_target " + Calls.virtual_target(r, x).string())
    end
    env.out.print("known_target " + Calls.known_target(x).string())
    env.out.print("kept " + Calls.pick_number(U32(1), Box(1)).string())
