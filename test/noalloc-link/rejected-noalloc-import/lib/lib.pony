class val Box
  let n: U64

  new val create(n': U64) =>
    n = n'

class Kept
  var last: (Box val | None) = None

  fun \noalloc\ ref store(x: Box val) =>
    last = x

trait val GoodOp
  fun run(b: Box box): U64

primitive GoodOp1 is GoodOp
  fun run(b: Box box): U64 => b.n + 1

primitive GoodOp2 is GoodOp
  fun run(b: Box box): U64 => b.n + 2

primitive GoodOp3 is GoodOp
  fun run(b: Box box): U64 => b.n + 3

primitive GoodOp4 is GoodOp
  fun run(b: Box box): U64 => b.n + 4

primitive GoodOp5 is GoodOp
  fun run(b: Box box): U64 => Box(b.n + 5).n

primitive CapturePeek
  fun \noalloc, noinline\ apply(
    k: Kept ref,
    a: Box val,
    op: GoodOp,
    b: Box box)
    : U64
  =>
    k.store(a)
    a.n + _run(op, b)

  fun _run(op: GoodOp, b: Box box): U64 =>
    op.run(b)

trait val BadOp
  fun run(k: Kept ref, b: Box box): U64

primitive BadOp1 is BadOp
  fun run(k: Kept ref, b: Box box): U64 => b.n + 1

primitive BadOp2 is BadOp
  fun run(k: Kept ref, b: Box box): U64 => b.n + 2

primitive BadOp3 is BadOp
  fun run(k: Kept ref, b: Box box): U64 => b.n + 3

primitive BadOp4 is BadOp
  fun run(k: Kept ref, b: Box box): U64 => b.n + 4

primitive BadOp5 is BadOp
  fun run(k: Kept ref, b: Box box): U64 =>
    let tmp = Box(b.n + 5)
    k.store(tmp)
    tmp.n

// Does not capture `a`, but allocates through its virtual call.
primitive AllocPeek
  fun \noalloc, noinline\ apply(
    k: Kept ref,
    a: Box box,
    op: BadOp,
    b: Box box)
    : U64
  =>
    a.n + _run(op, k, b)

  fun _run(op: BadOp, k: Kept ref, b: Box box): U64 =>
    op.run(k, b)
