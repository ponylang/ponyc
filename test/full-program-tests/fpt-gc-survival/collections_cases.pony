use "collections"

type GS07S is (String | Array[((String, val->GS07S) | None)] val)
type GS07Json is (None | String | Map[String, box->GS07Json])

type GS07Q is (String | Array[box->GS07P])
type GS07P is (GS07Q, U8)

actor GS07Main
  let _runner: _Runner
  let _idx: USize
  let _arrays: Array[Array[((String, val->GS07S) | None)] val] = []
  let _maps: Array[Map[String, box->GS07Json]] = []
  let _tuples: Array[(box->GS07P | (GS07Q, U8))] = []

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    _fill(0)

  be _fill(n: USize) =>
    for i in Range[USize].till(0, 20) do
      let text = "value" + _maps.size().string()
      _arrays.push(_array(_arrays.size()))
      let m = Map[String, box->GS07Json]
      m("k") = consume text
      _maps.push(m)
      _tuples.push(("value" + _tuples.size().string(), 1))
    end
    _collect()

    if n < 10 then _fill(n + 1) else _check() end

  be _check() =>
    var good: USize = 0

    for (i, a) in _arrays.pairs() do
      try
        match a(0)?
        | (let k: String, let x: String) =>
          if x == ("value" + i.string()) then good = good + 1 end
        end
      end
    end

    for (i, m) in _maps.pairs() do
      try
        if (m("k")? as String) == ("value" + i.string()) then
          good = good + 1
        end
      end
    end

    for (i, t) in _tuples.pairs() do
      match t
      | (let x: String, let n: U8) =>
        if x == ("value" + i.string()) then good = good + 1 end
      end
    end

    let total = _arrays.size() + _maps.size() + _tuples.size()
    _runner.done(
      _idx,
      good == total,
      "good=" + good.string() + " total=" + total.string())

  fun _array(i: USize): Array[((String, val->GS07S) | None)] val =>
    recover val
      let text: String val = "value" + i.string()
      [as ((String, val->GS07S) | None): ("k", text)]
    end

  fun _collect() =>
    @pony_triggergc(@pony_ctx())
    var j: USize = 0
    while j < 500 do
      String.>append("garbage" + j.string())
      j = j + 1
    end
