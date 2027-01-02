// Cross-package \noalloc, noinline\ methods with virtual calls. A caller that
// passes a new object to a capturing callee is rejected; a callee that
// allocates through its virtual call is rejected in its own module without
// rejecting a caller whose new object is not captured.
use "lib"

primitive Caller
  fun \noalloc\ captures_new(k: Kept ref, op: GoodOp, b: Box box): U64 =>
    CapturePeek(k, Box(b.n), op, b)

  fun \noalloc\ callee_allocs(k: Kept ref, op: BadOp, b: Box box): U64 =>
    AllocPeek(k, Box(b.n), op, b)

actor Main
  new create(env: Env) =>
    let k: Kept ref = Kept
    let good_op: GoodOp =
      if env.args.size() > 0 then GoodOp1 else GoodOp2 end
    let bad_op: BadOp =
      if env.args.size() > 0 then BadOp1 else BadOp2 end
    var sum = Caller.captures_new(k, good_op, Box(1)) +
      Caller.callee_allocs(k, bad_op, Box(1))
    for op in [as GoodOp: GoodOp1; GoodOp2; GoodOp3; GoodOp4; GoodOp5].values()
    do
      sum = sum + op.run(Box(1))
    end
    for op in [as BadOp: BadOp1; BadOp2; BadOp3; BadOp4; BadOp5].values() do
      sum = sum + op.run(k, Box(1))
    end
    env.out.print(sum.string())
