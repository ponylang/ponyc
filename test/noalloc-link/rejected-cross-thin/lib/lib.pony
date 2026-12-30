class Object
  var n: U64

  new create(n': U64) =>
    n = n'

class Kept
  var object': (Object | None) = None

  new create() =>
    None

trait val Nested
  fun run(o: Object): U64

primitive Nested1 is Nested
  fun run(o: Object): U64 => o.n + 1

primitive Nested2 is Nested
  fun run(o: Object): U64 => o.n + 2

primitive Nested3 is Nested
  fun run(o: Object): U64 => o.n + 3

primitive Nested4 is Nested
  fun run(o: Object): U64 => o.n + 4

// Without an allocation here, prepare_noalloc_modules downgrades Nest._run to
// pony.noalloc instead of pony.recorded_call.
primitive Nested5 is Nested
  fun run(o: Object): U64 => Object(o.n + 5).n

primitive Nest
  fun \noalloc\ apply(m: Nested, o: Object): U64 =>
    _run(m, o)

  fun _run(m: Nested, o: Object): U64 =>
    m.run(o)

trait val DetAllocJob
  fun job(o: Object): U64

primitive DetAlloc1 is DetAllocJob
  fun job(o: Object): U64 => Nest(Nested1, o)

primitive DetAlloc2 is DetAllocJob
  fun job(o: Object): U64 => Nest(Nested2, o)

primitive DetAlloc3 is DetAllocJob
  fun job(o: Object): U64 => Nest(Nested3, o)

primitive DetAlloc4 is DetAllocJob
  fun job(o: Object): U64 => Nest(Nested4, o)

primitive DetAlloc5 is DetAllocJob
  fun job(o: Object): U64 =>
    Nest(Nested1, o) + Array[U64](o.n.usize() + 2).size().u64()

primitive DetNoInlineAlloc is DetAllocJob
  fun \noinline\ job(o: Object): U64 =>
    Nest(Nested1, o) + Array[U64](o.n.usize() + 3).size().u64()

primitive DetAllocStart
  fun \noalloc\ apply(j: DetAllocJob, o: Object): U64 =>
    _start(j, o)

  fun _start(j: DetAllocJob, o: Object): U64 =>
    j.job(o)

primitive CaptureTuple
  fun \noalloc, noinline\ take(k: Kept, t: (Object, U64)): U64 =>
    k.object' = t._1
    t._1.n + t._2

trait val CaptureVirtOp
  fun \noalloc\ run(k: Kept, o: Object): U64

primitive CaptureVirt1 is CaptureVirtOp
  fun \noalloc, noinline\ run(k: Kept, o: Object): U64 => o.n + 1

primitive CaptureVirt2 is CaptureVirtOp
  fun \noalloc, noinline\ run(k: Kept, o: Object): U64 => o.n + 2

primitive CaptureVirt3 is CaptureVirtOp
  fun \noalloc, noinline\ run(k: Kept, o: Object): U64 => o.n + 3

primitive CaptureVirt4 is CaptureVirtOp
  fun \noalloc, noinline\ run(k: Kept, o: Object): U64 => o.n + 4

primitive CaptureVirt5 is CaptureVirtOp
  fun \noalloc, noinline\ run(k: Kept, o: Object): U64 =>
    k.object' = o
    o.n + 5

trait val BareAlloc
  fun @run(o: Object): U64

primitive BareAlloc1 is BareAlloc
  fun @run(o: Object): U64 => o.n + 1

primitive BareAlloc2 is BareAlloc
  fun @run(o: Object): U64 => o.n + 2

primitive BareAlloc3 is BareAlloc
  fun @run(o: Object): U64 => o.n + 3

primitive BareAlloc4 is BareAlloc
  fun @run(o: Object): U64 => o.n + 4

primitive BareAlloc5 is BareAlloc
  fun @run(o: Object): U64 =>
    Array[U64](o.n.usize() + 2).size().u64() + o.n

primitive CaptureBare
  fun \noinline\ @take(k: Kept, o: Object): U64 =>
    k.object' = o
    o.n

trait val DynOuter
  fun job(m: Nested, o: Object): U64

primitive DynOuter1 is DynOuter
  fun \noinline\ job(m: Nested, o: Object): U64 =>
    Nest(m, o)

primitive DynOuter2 is DynOuter
  fun job(m: Nested, o: Object): U64 => o.n + 2

primitive DynOuter3 is DynOuter
  fun job(m: Nested, o: Object): U64 => o.n + 3

primitive DynOuter4 is DynOuter
  fun job(m: Nested, o: Object): U64 => o.n + 4

primitive DynOuter5 is DynOuter
  fun job(m: Nested, o: Object): U64 => Object(o.n + 5).n

trait val NestedCap
  fun run(k: Kept, o: Object): U64

primitive NestedCap1 is NestedCap
  fun run(k: Kept, o: Object): U64 =>
    k.object' = o
    o.n + 1

primitive NestedCap2 is NestedCap
  fun run(k: Kept, o: Object): U64 => o.n + 2

primitive NestedCap3 is NestedCap
  fun run(k: Kept, o: Object): U64 => o.n + 3

primitive NestedCap4 is NestedCap
  fun run(k: Kept, o: Object): U64 => o.n + 4

primitive NestedCap5 is NestedCap
  fun run(k: Kept, o: Object): U64 => Object(o.n + 5).n

primitive NestCap
  fun \noalloc\ apply(m: NestedCap, k: Kept, o: Object): U64 =>
    _run(m, k, o)

  fun _run(m: NestedCap, k: Kept, o: Object): U64 =>
    m.run(k, o)

trait val CapOuter
  fun job(k: Kept, o: Object): U64

primitive CapOuter1 is CapOuter
  fun \noinline\ job(k: Kept, o: Object): U64 =>
    NestCap(NestedCap1, k, o)

primitive CapOuter2 is CapOuter
  fun job(k: Kept, o: Object): U64 => o.n + 2

primitive CapOuter3 is CapOuter
  fun job(k: Kept, o: Object): U64 => o.n + 3

primitive CapOuter4 is CapOuter
  fun job(k: Kept, o: Object): U64 => o.n + 4

primitive CapOuter5 is CapOuter
  fun job(k: Kept, o: Object): U64 => Object(o.n + 5).n
