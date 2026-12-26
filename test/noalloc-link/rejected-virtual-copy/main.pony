// ForwardFew can only run One or Stores, so ponyc turns its call into a direct
// call to each of them. With ThinLTO, this package gets a copy of Stores.put
// for that. LTO finds out that it runs One.put, and that Forward runs
// Stores.put, so Forward calls the copy. In this package, Keep.store also gets
// `true`, so the object that the copy makes needs the heap.
use "keep"
use "lib"

primitive Run
  fun \noalloc\ apply(n: U64): U64 =>
    ForwardFew(One, n) + Forward(Stores, n)

actor Main
  new create(env: Env) =>
    let n = env.args.size().u64()
    let kept = Kept
    Keep.store(kept, Object(3), true)
    env.out.print(
      match kept.object'
      | let o: Object => o.n.string()
      else "none"
      end)

    for p in [as Put: Zero; One; Two; Three; Four; Stores].values() do
      env.out.print(Forward(p, n).string())
    end

    env.out.print(Run(n).string())
    env.out.print(ForwardFew(Stores, n).string())
