use @pony_ctx[Pointer[None]]()
use @pony_triggergc[None](ctx: Pointer[None])
use @printf[I32](fmt: Pointer[U8] tag, ...)

// The chained call in `chain` was checked against a behavior, and calls a
// function of a class. The function calls pony_triggergc, so the garbage
// collector runs the next time it can. The receiver is the value of the call,
// so it's still in use, and `chain` has the only reference to it. If the
// collector frees it, a new object gets its address.
//
// Keep each call to `chain` in a statement of its own. The collector can't run
// during a call in the condition of an `if`, or in an argument after the first.

interface tag Runs
  be run()

interface tag RunsFunction
  fun tag run()

class Collects
  let _padding: U64 = 1

  fun \noinline\ tag run() => Collect(8)

primitive Collect
  fun \noinline\ apply(depth: U64) =>
    if depth == 4 then @pony_triggergc(@pony_ctx()) end
    if depth > 0 then apply(depth - 1) end

primitive Report
  fun \noinline\ apply(name: String, live: Any tag) =>
    let result = if reused(live) then "freed" else "not freed" end
    @printf("%s: %s\n".cstring(), name.cstring(), result.cstring())

  fun \noinline\ reused(live: Any tag): Bool =>
    // The array can get the address too. Its buffer is too large for that.
    let made = Array[Collects tag](1000)
    if made is live then return true end

    var i: USize = 0
    while i < 1000 do
      made.push(Collects)
      i = i + 1
    end

    for c in made.values() do
      if c is live then return true end
    end
    false

interface ref Makes[A: Runs tag]
  fun ref apply(): A

class ref Maker
  fun \noinline\ ref apply(): Collects tag => Collects

actor Main
  new create(env: Env) => Case(0)

// Each case has its own actor, so that the heap doesn't have memory that an
// earlier case freed. The new objects could get that memory and miss the
// address that this case looks for.
actor Case
  new create(n: U64) => check(n)

  be check(n: U64) =>
    match n
    | 0 =>
      let live = chain[Collects tag](Maker)
      Report("class", live)
    | 1 =>
      let live = chain[RunsFunction](Maker)
      Report("interface", live)
    end
    if n < 1 then Case(n + 1) end

  fun \noinline\ chain[A: Runs tag](maker: Makes[A]): A =>
    let made = maker() .> run()
    made
