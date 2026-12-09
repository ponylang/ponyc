// An embedded struct with no size z has the same address as the embedded
// class e that follows it: in Direct, z is a field of the holder, and in
// Nested, z is the last field of an embedded struct with a size. Pair and the
// take message hold z before e, so the GC traces z first, both in Main's heap
// and in a message. E's String must survive GC either way.
struct Z
  new val create() => None

struct EndsInZ
  let y: U64 = 2
  embed z: Z val = Z
  new val create() => None

class E
  let s: String
  new val create(s': String) => s = s'

class Direct
  let a: U64 = 1
  embed z: Z val = Z
  embed e: E val
  new val create(s: String) => e = E(s)

class Nested
  embed ends: EndsInZ val = EndsInZ
  embed e: E val
  new val create(s: String) => e = E(s)

class Pair
  let z: Z val
  let e: E val
  new create(z': Z val, e': E val) => (z, e) = (z', e')

primitive Text
  fun apply(c: U8): String =>
    String.from_array(recover val Array[U8].init(c, 40) end)

actor Receiver
  let _zs: Array[Z val] = Array[Z val]
  var _es: Array[E val] = Array[E val]
  let _env: Env

  new create(env: Env) => _env = env

  be take(z: Z val, e: E val) =>
    _zs.push(z)
    _es.push(e)

  be check() =>
    // Main sends this after its last collection, so a String that Main's GC
    // freed by mistake has been reused by then.
    for e in _es.values() do
      if e.s != Text('x') then
        _env.err.print("a String received in a message was freed")
        _env.exitcode(1)
      end
    end

actor Main
  let _env: Env
  let _pairs: Array[Pair] = Array[Pair]
  let _receiver: Receiver
  var _garbage: Array[String] = Array[String]
  var _round: USize = 0

  new create(env: Env) =>
    _env = env
    _receiver = Receiver(env)
    var i: USize = 0
    while i < 25 do
      let d = Direct(Text('x'))
      let n = Nested(Text('x'))
      if ((digestof d.z) != (digestof d.e)) or
        ((digestof n.ends.z) != (digestof n.e))
      then
        env.err.print("z and e don't have the same address")
        env.exitcode(1)
      end
      _pairs.push(Pair(d.z, d.e))
      _pairs.push(Pair(n.ends.z, n.e))
      i = i + 1
    end
    let d = Direct(Text('x'))
    let n = Nested(Text('x'))
    _receiver.take(d.z, d.e)
    _receiver.take(n.ends.z, n.e)
    _churn()

  be _churn() =>
    // Kept until the next round, so the optimizer can't remove them.
    _garbage = Array[String](500)
    var i: USize = 0
    while i < 500 do
      _garbage.push(Text('y'))
      i = i + 1
    end
    _round = _round + 1
    if _round < 50 then
      _churn()
    else
      var bad: USize = 0
      for p in _pairs.values() do
        if p.e.s != Text('x') then bad = bad + 1 end
      end
      if bad != 0 then
        _env.err.print(bad.string() + " Strings in Main's heap were freed")
        _env.exitcode(1)
      end
      _receiver.check()
    end
