// The object that Stores.put makes stays on the stack in a copy of Keep.store
// that only gets `false`. With ThinLTO, this package can have such a copy, but
// the virtual call runs the put of lib, which allocates.
use "lib"

primitive Caller
  fun \noalloc\ call(p: Put, n: U64): U64 => Forward(p, n)

actor Main
  new create(env: Env) =>
    KeepOne(env.out).run()
    let puts = [as Put: Zero; One; Two; Three; Stores]

    for p in puts.values() do
      env.out.print(Caller.call(p, env.args.size().u64()).string())
    end
