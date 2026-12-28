use "lib"

class Name
  let n: U64
  new create(n': U64) => n = n'

primitive Marked
  fun \noalloc, inline\ apply(keeper: Keeper, n: U64): U64 =>
    Mix(keeper, Object(n), n, false)

// The methods call each other in turns. They can collect, because they
// allocate, so each call has to be a jump. The object of Marked or Unmarked is
// on the stack of the method that LTO inlines it into, and LLVM makes no jump
// out of a function that aligns its stack.
class Turns
  let _keeper: Keeper = Keeper
  var _name: (Name | None) = None
  var n: U64

  new create(n': U64) => n = n'

  fun ref ping(turns: USize) =>
    _name = Name(n)
    n = Marked(_keeper, n)
    if turns > 0 then pong(turns - 1) end

  fun ref pong(turns: USize) =>
    _name = Name(n + 1)
    n = Marked(_keeper, n + 3)
    if turns > 0 then ping(turns - 1) end

  fun ref tick(turns: USize) =>
    _name = Name(n)
    n = Unmarked(_keeper, n)
    if turns > 0 then tock(turns - 1) end

  fun ref tock(turns: USize) =>
    _name = Name(n + 1)
    n = Unmarked(_keeper, n + 3)
    if turns > 0 then tick(turns - 1) end

actor Main
  new create(env: Env) =>
    run(env)

  be run(env: Env) =>
    // On 32-bit x86, arguments aren't in registers, so these calls can't be
    // jumps, and each one needs a stack frame.
    let turns: USize = ifdef x86 and ilp32 then 1_000 else 1_000_000 end
    let marked: Turns ref = Turns(env.args.size().u64())
    marked.ping(turns)
    let unmarked: Turns ref = Turns(env.args.size().u64())
    unmarked.tick(turns)
    env.out.print((marked.n == unmarked.n).string())
