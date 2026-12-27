// The object that Stores.put makes stays on the stack in a copy of Keep.store
// that only gets `false`. With ThinLTO, this package can have such a copy, but
// the virtual call runs the put of lib, which allocates.
use "lib"

primitive Caller
  fun \noalloc\ call(p: Put, n: U64): U64 => Forward(p, n)

  // PutTwice.twice makes another virtual call, which can run Stores.put.
  fun \noalloc\ run_twice(p: Twice, n: U64): U64 => _twice(p, n)

  fun _twice(p: Twice, n: U64): U64 => p.twice(n)

  // LTO finds out that this runs New.make.
  fun \noalloc\ run_new(o: Object, n: U64): Object => _make(New, o, n)

  fun _make(m: Make, o: Object, n: U64): Object => m.make(o, n)

  fun make(m: Make, o: Object, n: U64): Object => _make(m, o, n)

  // LTO finds out that this runs the string of U32. A vtable has a function for
  // it that unboxes the number first.
  fun \noalloc\ digits(n: U64): USize => Digits(U32(70000), n)

actor Main
  new create(env: Env) =>
    KeepOne(env.out).run()
    let puts = [as Put: Zero; One; Two; Three; Stores]

    for p in puts.values() do
      env.out.print(Caller.call(p, env.args.size().u64()).string())
    end

    let twices = [as Twice: Twice1; Twice2; Twice3; Twice4; PutTwice(Stores)]

    for t in twices.values() do
      env.out.print(Caller.run_twice(t, env.args.size().u64()).string())
    end

    let n = env.args.size().u64()
    var o = Caller.run_new(Object(n), n)

    for m in [as Make: Make1; Make2; Make3; Make4; New].values() do
      o = Caller.make(m, o, n)
    end
    for s in [as Stringable val: U64(5); "a"; U8(3); true; I32(4)].values() do
      env.out.print(Digits(s, n).string())
    end
    env.out.print(Caller.digits(n).string())
    env.out.print((Before.other(o, n).n + After.other(o, n).n).string())
