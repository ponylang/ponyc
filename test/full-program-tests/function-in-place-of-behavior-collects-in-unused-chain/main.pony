use @pony_ctx[Pointer[None]]()
use @pony_triggergc[None](ctx: Pointer[None])
use @printf[I32](fmt: Pointer[U8] tag, ...)

// The chained call in `unused_chain` was checked against a behavior, and calls
// a function. Its value isn't used, so the garbage collector can run while the
// function runs. If the collector runs, it frees an object that nothing holds,
// and a new object gets that object's address.

interface tag Runs
  be run(name: String)

class RunsInClass
  fun \noinline\ tag run(name: String) => Report(name)

actor RunsInActor
  fun \noinline\ tag run(name: String) => Report(name)

class Garbage
  let _padding: U64 = 1

primitive Report
  fun \noinline\ apply(name: String) =>
    let address = digestof garbage()
    collect(8)
    let result = if reused(address) then "freed" else "not freed" end
    @printf("%s: %s\n".cstring(), name.cstring(), result.cstring())

  fun \noinline\ garbage(): Garbage => Garbage

  fun \noinline\ collect(depth: U64) =>
    if depth == 4 then @pony_triggergc(@pony_ctx()) end
    if depth > 0 then collect(depth - 1) end

  fun \noinline\ reused(address: USize): Bool =>
    // The array can get the address too. Its buffer is too large for that.
    let made = Array[Garbage](1000)
    if (digestof made) == address then return true end

    var i: USize = 0
    while i < 1000 do
      made.push(garbage())
      i = i + 1
    end

    for g in made.values() do
      if (digestof g) == address then return true end
    end
    false

actor Main
  new create(env: Env) => Case(0)

// Each case has its own actor, so that the heap doesn't have memory that an
// earlier case freed. The new objects could get that memory and miss the
// address that this case looks for.
actor Case
  new create(n: U64) => check(n)

  be check(n: U64) =>
    match n
    | 0 => unused_chain[RunsInClass tag](RunsInClass, "class")
    | 1 => unused_chain[RunsInActor](RunsInActor, "actor")
    end
    if n < 1 then Case(n + 1) end

  fun \noinline\ unused_chain[A: Runs tag](a: A, name: String) =>
    a .> run(name)
