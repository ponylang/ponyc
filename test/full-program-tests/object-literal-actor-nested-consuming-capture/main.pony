use @pony_exitcode[None](code: I32)

// Consuming captures in literals nested in an actor literal's field
// initialisers, and of a variable together with one of its fields. The actors
// pass the exit code along, and each check sets one bit of it.

interface tag Checker
  be check(code: I32)

class Holder
  var b: Array[U8] iso = recover [7] end
  var r: Array[U8] ref = [5]

primitive Longer
  fun apply(a: Array[U8] iso): Array[U8] iso^ => (consume a) .> push(8)

interface tag Starter
  be go()

class Keeper
  var s: (Starter | None) = None
  fun ref keep(s': Starter) => s = s'

actor Main
  new create(env: Env) =>
    let n: U8 = 4
    let one: Array[U8] iso = recover [1] end
    let two: Array[U8] iso = recover [1; 2] end
    let h: Holder iso = recover Holder end

    let last: Checker = object
      be check(code: I32) => @pony_exitcode(code)
    end

    let nested: Checker = object
      let to: Checker = last

      // The class is not an actor, so its initialisers run in this actor.
      let inner: _Inner = object
        let size: USize = one.size()
        let a: Array[U8] iso = consume one
        let m: U8 = n
        fun ref ok(): Bool => (a .> push(3)).size() == (size + 1)
        fun number(): U8 => m
      end

      let other: Checker = object
        let next: Checker = last
        let a: Array[U8] iso = consume two

        be check(code: I32) =>
          next.check(if a.size() == 2 then code or 4 else code end)
      end

      be check(code: I32) =>
        var c = code
        if inner.ok() then c = c or 1 end
        if inner.number() == 4 then c = c or 2 end
        other.check(c)
    end

    // The assignment to `h.b` changes the actor's `h`.
    let whole: Checker = object
      let to: Checker = nested
      let mine: Holder iso = (h.b = Longer(consume h.b); consume h)

      be check(code: I32) =>
        to.check(if mine.b.size() == 2 then code or 8 else code end)
    end

    // Through an `iso`, a `ref` field goes to the new actor as a `tag`.
    let k: Holder iso = recover Holder end
    let before = digestof k.r

    // `debug` is a build flag in the condition, not the variable.
    let debug: Array[U8] iso = recover [1] end
    let flagged: Checker = object
      let to: Checker = whole
      let kept: Array[U8] iso = consume debug
      let flag: _Flag = object
        let set: Bool = ifdef debug then true else false end
        be check(code: I32, expected: Bool, to': Checker) =>
          to'.check(if set == expected then code or 32 else code end)
      end

      be check(code: I32) =>
        flag.check(code, ifdef debug then true else false end, to)
    end

    // A lambda body and a method each hold a literal that reads `n`.
    let from_lambda = {(): _Number => object
      let m: U8 = n
      fun number(): U8 => m
    end}
    let from_method = object
      fun make(): _Number =>
        object
          let m: U8 = n + 1
          fun number(): U8 => m
        end
    end
    let read =
      if (from_lambda().number() + from_method.make().number()) == 9 then
        I32(64)
      else
        I32(0)
      end
    let keeper = Keeper
    k.r = (keeper.keep(object
      let to: Checker = flagged
      let extra: I32 = read
      let old: Any tag = consume k.r
      let same: USize = before

      be go() =>
        to.check(if (digestof old) == same then extra or 16 else extra end)
    end); recover [1] end)

    match keeper.s
    | let s: Starter => s.go()
    end

interface tag _Flag
  be check(code: I32, expected: Bool, to': Checker)

interface _Number
  fun number(): U8

interface _Inner
  fun ref ok(): Bool
  fun number(): U8
