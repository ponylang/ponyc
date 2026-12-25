use @pony_exitcode[None](code: I32)
use @pony_get_exitcode[I32]()

// Hold[X iso] and Hold[X iso^] have one trace function, which is made for the
// first that the compiler finds. A One is a T[X iso] and not a T[X iso^], and a
// Two is the reverse, so one of the two isn't a T of that Hold. The trace still
// has to find the tuple member that holds each object, and follow its fields.

class X

trait T[A]

// The exit code is 1 in any case, because the program finalizes every object
// that is left when it stops.
class Mark
  fun _final() => @pony_exitcode(1)

class One is T[X iso]
  let mark: Mark = Mark

class Two is T[X iso^]
  let s: String
  new create(i: USize) => s = Text(i)

primitive Text
  fun apply(i: USize): String =>
    recover String.>append("made at ").>append(i.string()) end

class Hold[A]
  let t: ((U8, T[A]) | (U16, None))
  new create(t': ((U8, T[A]) | (U16, None))) => t = t'

actor Main
  let _env: Env
  // These are Any, so that the compiler finds only one of T[X iso] and
  // T[X iso^], through the Hold that it finds first. Then reach records the
  // object of the other Hold as a subtype of that T, but not for a match.
  let _first: Any ref = Hold[X iso]((U8(1), One))
  let _holds: Array[Any ref] = _holds.create()

  new create(env: Env) =>
    _env = env
    var i: USize = 0
    while i < 100 do
      _holds.push(Hold[X iso^]((U8(1), Two(i))))
      i = i + 1
    end
    churn(20)

  be churn(n: USize) =>
    let junk = Array[String]
    var i: USize = 0
    while i < 20000 do
      junk.push(recover String.>append("junk in ").>append(i.string()) end)
      i = i + 1
    end
    if n > 0 then churn(n - 1) else check() end

  fun check() =>
    var good: USize = 0
    for (i, hold) in _holds.pairs() do
      match try (hold as Hold[X iso^] box).t else (U16(0), None) end
      | (let _: U8, let two: Two box) =>
        if two.s == Text(i) then good = good + 1 end
      end
    end
    let one = if @pony_get_exitcode() == 0 then "kept" else "freed" end
    _env.out.print(good.string() + ", mark of One " + one)
