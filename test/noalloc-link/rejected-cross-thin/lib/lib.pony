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
