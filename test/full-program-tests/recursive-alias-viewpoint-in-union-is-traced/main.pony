use "collections"

use @pony_ctx[Pointer[None]]()
use @pony_triggergc[None](ctx: Pointer[None])

// An element of an array is traced by its type. Here that is a union with a
// tuple that has a viewpoint on a recursive alias in it, both in an array and
// in the array that a Map keeps its entries in. If the viewpoint isn't traced,
// the strings are freed while they're in use.

type S is (String | Array[((String, val->S) | None)] val)
type Json is (None | String | Map[String, box->Json])

// `(box->P | (Q, U8))` is stored in place, as one tuple.
type Q is (String | Array[box->P])
type P is (Q, U8)

actor Main
  let _env: Env
  let _arrays: Array[Array[((String, val->S) | None)] val] = []
  let _maps: Array[Map[String, box->Json]] = []
  let _tuples: Array[(box->P | (Q, U8))] = []

  new create(env: Env) =>
    _env = env
    _fill(0)

  be _fill(n: USize) =>
    for i in Range[USize].till(0, 20) do
      let text = "value" + _maps.size().string()
      _arrays.push(_array(_arrays.size()))
      let m = Map[String, box->Json]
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

    if good != (_arrays.size() + _maps.size() + _tuples.size()) then
      _env.out.print("only " + good.string() + " values are intact")
      _env.exitcode(1)
    end

  fun _array(i: USize): Array[((String, val->S) | None)] val =>
    recover val
      let text: String val = "value" + i.string()
      [as ((String, val->S) | None): ("k", text)]
    end

  fun _collect() =>
    // A collection runs after the behavior. New strings then take the memory of
    // the ones that it freed.
    @pony_triggergc(@pony_ctx())
    var j: USize = 0
    while j < 500 do
      String.>append("garbage" + j.string())
      j = j + 1
    end
