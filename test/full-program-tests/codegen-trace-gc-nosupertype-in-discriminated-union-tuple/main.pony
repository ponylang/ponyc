// Sending and forwarding a discriminated tuple union that pairs an `Any tag`
// arm with a `\nosupertype\` tuple arm traces the `\nosupertype\` element and
// its fields. Both sender and receiver churn allocations so GC runs on each.
class \nosupertype\ NoSup
  let payload: String

  new iso create(s: String iso) =>
    payload = consume s

type DiscUnion is ((U32, Any tag) | (String, (U32, NoSup iso)))

actor Relay
  let _sink: Sink

  new create(sink: Sink) =>
    _sink = sink

  be forward(x: DiscUnion) =>
    _sink.take(consume x)

actor Sink
  let _out: OutStream
  let _expected: String val
  embed _held: Array[DiscUnion] = _held.create()
  var _sender_done: Bool = false
  var _receiver_done: Bool = false

  new create(out: OutStream, expected: String val) =>
    _out = out
    _expected = expected

  be take(x: DiscUnion) =>
    _held.push(consume x)
    churn(0)

  be sender_done() =>
    _sender_done = true
    _maybe_check()

  be churn(n: USize) =>
    var i: USize = 0
    while i < 2000 do
      let s = String(256)
      s.append("zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz")
      i = i + 1
    end
    if n < 200 then
      churn(n + 1)
    else
      _receiver_done = true
      _maybe_check()
    end

  fun ref _maybe_check() =>
    if _sender_done and _receiver_done then
      check()
    end

  fun ref check() =>
    try
      match _held.pop()?
      | (let tag_str: String, (let u: U32, let n: NoSup iso)) =>
        let n_val: NoSup val = consume n
        if n_val.payload == _expected then
          _out.print(tag_str + ":" + u.string() + ":ok")
        else
          _out.print("corrupted:" + n_val.payload)
        end
      else
        _out.print("else")
      end
    else
      _out.print("empty")
    end

actor Main
  let _sink: Sink

  new create(env: Env) =>
    let expected: String val =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789abcdefghijklmnopqrstuvwxyz"
    let sink = Sink(env.out, expected)
    _sink = sink
    let relay = Relay(sink)
    let s: String iso = recover String .> append(expected) end
    let x: DiscUnion = ("ok", (U32(42), NoSup(consume s)))
    relay.forward(consume x)
    churn(0)

  be churn(n: USize) =>
    var i: USize = 0
    while i < 2000 do
      let s = String(256)
      s.append("yyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyy")
      i = i + 1
    end
    if n < 200 then
      churn(n + 1)
    else
      _sink.sender_done()
    end
