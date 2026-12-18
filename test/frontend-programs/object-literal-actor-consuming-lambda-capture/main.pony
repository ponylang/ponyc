use @pony_exitcode[None](code: I32)

// An actor literal sits in a lambda's capture value. When a field initialiser
// of the literal consumes an earlier capture, or a field of one, the value
// moves into the new actor where the literal is written. The assignment around
// the literal gives the capture a new value. Each check sets one bit of the
// exit code.

class Holder
  var b: Array[U8] iso = recover Array[U8] .> push(7) end

actor Collector
  var _code: I32 = 0
  var _count: USize = 0

  be add(bit: I32) =>
    _code = _code or bit
    _count = _count + 1
    if _count == 6 then @pony_exitcode(_code) end

actor Main
  new create(env: Env) =>
    let c = Collector

    let path = {ref ()(c: Collector = c, h: Holder ref = Holder,
      a: None = (h.b = ((object
        let t: Array[U8] iso = consume h.b

        be go(to: Collector) =>
          if (t.size() == 1) and (try t(0)? == 7 else false end) then
            to.add(1)
          else
            to.add(0)
          end
      end).go(c); recover Array[U8] .> push(8) .> push(9) end); None)) =>
        c.add(if h.b.size() == 2 then 2 else 0 end)}
    path()

    let direct = {ref ()(c: Collector = c,
      b: Array[U8] iso = recover Array[U8] .> push(5) end,
      a: None = (b = ((object
        let t: Array[U8] iso = consume b

        be go(to: Collector) =>
          if (t.size() == 1) and (try t(0)? == 5 else false end) then
            to.add(4)
          else
            to.add(0)
          end
      end).go(c); recover Array[U8] end); None)) =>
        c.add(if b.size() == 0 then 8 else 0 end)}
    direct()

    // A capture without a value starts with the outer variable's value.
    var s: String val = "outer"
    let no_value = {ref ()(c: Collector = c, s,
      a: None = (s = ((object
        var x: String val = consume s

        be go(to: Collector) =>
          to.add(if x == "outer" then 16 else 0 end)
      end).go(c); "new"); None)) =>
        c.add(if s == "new" then 32 else 0 end)}
    no_value()
