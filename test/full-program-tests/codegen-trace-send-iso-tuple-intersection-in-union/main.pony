use @pony_exitcode[None](code: I32)

// Main sends (((String iso, USize) & Any tag) | None) to Keeper. Keeper can
// widen it to ((String iso, USize) | None) and match the String out, so both
// the send and the receive have to trace the String as mutable, though Any tag
// alone traces only the box. If they don't, a GC in either actor can free the
// String while Keeper still holds it, and the Strings that churn allocates
// reuse its memory. Both actors churn, so both GCs run.

actor Keeper
  let _expected: String val
  let _held: Array[(((String iso, USize) & Any tag) | None)] = _held.create()

  new create(expected: String val) =>
    _expected = expected

  be keep(x: (((String iso, USize) & Any tag) | None)) =>
    _held.push(consume x)
    churn(0)

  be churn(n: USize) =>
    var i: USize = 0
    while i < 2000 do
      let s = String(256)
      s.append("zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz")
      i = i + 1
    end

    if n < 200 then churn(n + 1) else check() end

  fun ref check() =>
    try
      let h = _held.pop()?
      let u: ((String iso, USize) | None) = consume h
      match consume u
      | (let s: String iso, let k: USize) =>
        @pony_exitcode(if s == _expected then 0 else 1 end)
      else
        @pony_exitcode(2)
      end
    else
      @pony_exitcode(3)
    end

actor Main
  new create(env: Env) =>
    let expected: String val =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789abcdefghijklmnopqrstuvwxyz"
    let k = Keeper(expected)
    let s: String iso = recover String .> append(expected) end
    let t: (String iso, USize) = (consume s, 1)
    let x: ((String iso, USize) & Any tag) = consume t
    k.keep(consume x)
    churn(0)

  be churn(n: USize) =>
    var i: USize = 0
    while i < 2000 do
      let s = String(256)
      s.append("yyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyy")
      i = i + 1
    end

    if n < 200 then churn(n + 1) end
