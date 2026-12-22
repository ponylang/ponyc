use @pony_asio_event_get_disposable[Bool](event: AsioEventID)

// Each \noalloc\ method here reaches a runtime function that allocates, or that
// the compiler doesn't know. LTO can inline that function, the method, or both.
// The linker stops after 20 errors, so these are not in ../rejected.
actor Sink
  be ping() =>
    None

class Finalised
  let n: U64

  new create(n': U64) =>
    n = n'

  fun _final() =>
    None

primitive Maker
  fun \noalloc\ prim_make(n: U64): Finalised =>
    Finalised(n)

  fun \noalloc\ prim_create(): Sink =>
    _sink()

  fun _sink(): Sink =>
    Sink

  fun \noalloc\ prim_send(s: Sink) =>
    _send(s)

  fun _send(s: Sink) =>
    s.ping()

  fun \noalloc\ prim_realloc(a: Array[U64]) =>
    a.reserve(1000)

  // Only LTO finds out that this calls Gauge.read. There are too many other
  // sensors for ponyc.
  fun \noalloc\ prim_unknown(): Bool =>
    _read(Gauge)

  fun _read(s: Sensor): Bool =>
    s.read()

trait Sensor
  fun read(): Bool

class Gauge is Sensor
  fun read(): Bool =>
    @pony_asio_event_get_disposable(AsioEvent.none())

class SensorA is Sensor
  fun read(): Bool => true

class SensorB is Sensor
  fun read(): Bool => false

class SensorC is Sensor
  fun read(): Bool => true

class SensorD is Sensor
  fun read(): Bool => false

class SensorE is Sensor
  fun read(): Bool => true

struct Record
  var x: U64 = 0

  fun \noalloc\ record_make(n: U64): Array[U64] =>
    Array[U64].init(n, 3)

actor Worker
  var _data: Array[U8] = Array[U8]

  be \noalloc\ grow(n: USize) =>
    _data = Array[U8].init(0, n)

actor Main
  new create(env: Env) =>
    let n = env.args.size()
    let a = Array[U64]
    Maker.prim_realloc(a)
    Maker.prim_send(Maker.prim_create())
    Worker.grow(n)
    let sensors: Array[Sensor] =
      [Gauge; SensorA; SensorB; SensorC; SensorD; SensorE]
    try env.out.print(sensors(n)?.read().string()) end
    env.out.print(Maker.prim_unknown().string())
    env.out.print(
      (a.space().u64() + Maker.prim_make(n.u64()).n +
        Record.record_make(n.u64()).size().u64()).string())
