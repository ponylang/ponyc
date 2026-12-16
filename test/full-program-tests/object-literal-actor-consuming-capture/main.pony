use @pony_exitcode[None](code: I32)

// A field initialiser of an actor literal that consumes an outer variable, or
// a field of one, moves the value into the new actor. Each check sets one bit
// of the exit code.

interface tag Checker
  be check(extra: I32)

interface tag PathChecker
  be go(to: Checker, field_is_new: Bool)

class Holder
  var b: Array[U8] iso = recover Array[U8] .> push(7) end

class Keeper
  var p: (PathChecker | None) = None
  fun ref keep(p': PathChecker) => p = p'

actor Main
  new create(env: Env) =>
    let buf: Array[U8] iso = recover Array[U8] .> push(1) .> push(2) end
    let other: Array[U8] iso = recover Array[U8] .> push(9) end
    let a = object
      // `buf` is the current or a later field in both initialisers, so both
      // use the outer `buf`.
      let n: USize = buf.size()
      let buf: Array[U8] iso = consume buf
      let v: Array[U8] val =
        if n > 0 then consume val other else recover val Array[U8] end end

      be check(extra: I32) =>
        var code: I32 = extra
        if n == 2 then code = code or 1 end
        if buf.size() == 2 then code = code or 2 end
        if v.size() == 1 then code = code or 4 end
        buf.push(3)
        if buf.size() == 3 then code = code or 8 end
        @pony_exitcode(code)
    end

    // The new actor gets the old value of `h.b`, and the assignment gives the
    // field a new one.
    let h = Holder
    let k = Keeper
    h.b = (k.keep(object
      let t: Array[U8] iso = consume h.b

      be go(to: Checker, field_is_new: Bool) =>
        var extra: I32 = 0
        if (t.size() == 1) and (try t(0)? == 7 else false end) then
          extra = extra or 16
        end
        if field_is_new then extra = extra or 32 end
        to.check(extra)
    end); recover Array[U8] .> push(8) .> push(9) end)

    match k.p
    | let p: PathChecker => p.go(a, h.b.size() == 2)
    end
