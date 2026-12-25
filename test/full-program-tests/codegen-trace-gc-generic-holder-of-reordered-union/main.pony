use @pony_exitcode[None](code: I32)
use @pony_get_exitcode[I32]()

// Hold[X iso] and Hold[X iso^] share their code, and its traces have the types
// of only one of them. Hold[X iso] holds a Box[(X iso | None)], and
// Hold[X iso^] a Box[(None | X iso^)]. The traces still have to follow the
// fields of each Box, plain and in a tuple. A match on the tuple's element can
// miss a Box of one of the two, so the test uses the finalizer of Mark.

class X

// The exit code is 1 in any case, because the program finalizes every object
// that is left when it stops.
class Mark
  fun _final() => @pony_exitcode(1)

class Box[A: Any #any]
  let mark: Mark = Mark
  let s: String
  new create(i: USize) => s = Text(i)
  fun text(): String => s

class val Other
  fun text(): String => ""

primitive Text
  fun apply(i: USize): String =>
    recover String.>append("made at ").>append(i.string()) end

class Hold[A: Any #any]
  let plain: (Box[(A | None)] | Other)
  let tuple: ((None, (Box[(A | None)] | Other)) | None)

  new create(in_plain: (Box[(A | None)] | Other),
    in_tuple: (Box[(A | None)] | Other))
  =>
    plain = in_plain
    tuple = (None, in_tuple)

  fun good(i: USize): Bool => plain.text() == Text(i)

actor Main
  let _env: Env
  let _first: Array[Hold[X iso]] = _first.create()
  let _second: Array[Hold[X iso^]] = _second.create()

  new create(env: Env) =>
    _env = env
    var i: USize = 0
    while i < 500 do
      _first.push(Hold[X iso](Box[(X iso | None)](i), Box[(X iso | None)](i)))
      _second.push(Hold[X iso^](Box[(None | X iso^)](i),
        Box[(None | X iso^)](i)))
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
    var first: USize = 0
    var second: USize = 0
    for (i, h) in _first.pairs() do if h.good(i) then first = first + 1 end end
    for (i, h) in _second.pairs() do
      if h.good(i) then second = second + 1 end
    end
    let marks = if @pony_get_exitcode() == 0 then "kept" else "freed" end
    _env.out.print(
      first.string() + " " + second.string() + ", marks " + marks)
