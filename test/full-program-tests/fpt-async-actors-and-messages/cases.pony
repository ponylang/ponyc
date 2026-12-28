primitive AA01Low
primitive AA01High

class AA01FieldReaders
  let _value: I32
  let sum: I32

  new create(level: (AA01Low | AA01High)) =>
    match level
    | AA01Low => _value = 1
    | AA01High => _value = 5
    end

    let implicit = {(): I32 => _value}
    let listed = {()(_value): I32 => _value}
    let from_object = object fun apply(): I32 => _value end
    sum = implicit() + listed() + from_object()

  new from_actor(level: (AA01Low | AA01High), checker: AA01Checker) =>
    match level
    | AA01Low => _value = 1
    | AA01High => _value = 5
    end

    sum = 0
    object tag
      be apply() => checker(_value)
    end.apply()

  new from_repeat() =>
    repeat
      break
    until {(): Bool => _value == 1}() end

    _value = 2
    sum = _value

actor AA01Checker
  let _runner: _Runner
  let _idx: USize
  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
  be apply(value: I32) =>
    _runner.done(_idx, value == 5, "value=" + value.string() + " expected=5")

class AA01Main
  new create(runner: _Runner, idx: USize) =>
    if (AA01FieldReaders(AA01Low).sum == 3) and
      (AA01FieldReaders(AA01High).sum == 15) and
      (AA01FieldReaders.from_repeat().sum == 2)
    then
      AA01FieldReaders.from_actor(AA01High, AA01Checker(runner, idx))
    else
      runner.done(idx, false, "sync AA01FieldReaders mismatch")
    end

class AA02X
type AA02R is (AA02X iso | Array[AA02R])

trait AA02T[A: #any*, B]
  fun name(): String

class AA02V is AA02T[AA02X iso^, AA02R]
  let s: String
  new create(i: USize) => s = AA02Text(i)
  fun name(): String => "V " + s

class AA02K is AA02T[AA02X iso, AA02R]
  let s: String
  new create(i: USize) => s = AA02Text(i)
  fun name(): String => "K " + s

class AA02Data
  let s: String
  new create(i: USize) => s = AA02Text(i)

primitive AA02Text
  fun apply(i: USize): String =>
    recover String.>append("made at ").>append(i.string()) end

class AA02Hold[A: #any*]
  let t: ((U8, AA02T[A, AA02R], AA02Data) | (U16, None, None))
  let plain: AA02T[A, AA02R]

  new create(in_tuple: AA02T[A, AA02R], plain': AA02T[A, AA02R], i: USize) =>
    t = (U8(1), in_tuple, AA02Data(i))
    plain = plain'

  fun good(name: String, i: USize): Bool =>
    (let in_tuple, let beside) =
      match t
      | (_, let k: AA02K box, let d: this->AA02Data) => (k.name(), d.s)
      | (_, let v: AA02V box, let d: this->AA02Data) => (v.name(), d.s)
      else
        ("none", "none")
      end
    let expected: String = name + " " + AA02Text(i)
    (in_tuple == expected) and (beside == AA02Text(i)) and
      (plain.name() == expected)

// Do not reorder: keep _ks before _vs so ponyc reaches AA02Hold[AA02X iso]
// before AA02Hold[AA02X iso^].
actor AA02Main
  let _ks: Array[AA02Hold[AA02X iso]] = _ks.create()
  let _vs: Array[AA02Hold[AA02X iso^]] = _vs.create()
  let _sink: _LineSink
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _sink = _LineSink
    _runner = runner
    _idx = idx
    var i: USize = 0
    while i < 100 do
      _ks.push(AA02Hold[AA02X iso](AA02K(i), AA02K(i), i))
      _vs.push(AA02Hold[AA02X iso^](AA02V(i), AA02V(i), i))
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

  be check() =>
    var ks: USize = 0
    var vs: USize = 0
    for (i, h) in _ks.pairs() do if h.good("K", i) then ks = ks + 1 end end
    for (i, h) in _vs.pairs() do if h.good("V", i) then vs = vs + 1 end end
    _sink.print("K " + ks.string() + " V " + vs.string())
    _sink.finish("K 100 V 100\n", _runner, _idx)

class AA03D
  let x: U8
  let y: U8

  new create(c: Bool) =>
    if c then
      x = 1
      y = 2
      return
    else
      x = 3
      y = 4
      return
    end

class AA03R
  let x: U8

  new create(c: Bool) ? =>
    if c then
      x = 5
      return
    else
      error
    end

class AA03T
  let x: U8

  new create(c: Bool) =>
    try
      if c then error end
      return
    else
      return
    then
      x = 6
    end

struct AA03S
  var x: U8

  new create(c: Bool) ? =>
    if c then
      x = 7
      return
    else
      error
    end

primitive AA03P
  new create(c: Bool) ? =>
    if c then
      return
    else
      error
    end

struct AA03S0
  new create(c: Bool) ? =>
    if c then
      return
    else
      error
    end

actor AA03E
  let _x: U8

  new create(c: Bool, main: AA03Main) =>
    if c then
      _x = 8
      main.done(_x)
      return
    else
      _x = 9
      main.done(_x)
      return
    end

actor AA03Main
  let _runner: _Runner
  let _idx: USize
  let _digits: String ref = String
  var _done: USize = 0

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    let a = AA03D(true)
    let b = AA03D(false)
    let r =
      try
        AA03R(true)?.x
      else
        0
      end
    let r_error =
      try
        AA03R(false)?.x
      else
        9
      end
    let s =
      try
        AA03S(true)?.x
      else
        0
      end
    let s_error =
      try
        AA03S(false)?.x
      else
        9
      end
    let p = try AA03P(true)?; U8(1) else U8(0) end
    let p_error = try AA03P(false)?; U8(1) else U8(0) end
    let s0 = try AA03S0(true)?; U8(1) else U8(0) end
    let s0_error = try AA03S0(false)?; U8(1) else U8(0) end

    for v in [a.x; a.y; b.x; b.y; r; r_error; AA03T(true).x; AA03T(false).x; s
      s_error; p; p_error; s0; s0_error].values()
    do
      _digits.append(v.string())
    end
    AA03E(true, this)

  be done(x: U8) =>
    _digits.append(x.string())
    _done = _done + 1

    if _done == 1 then
      AA03E(false, this)
    else
      _runner.done(
        _idx,
        _digits == "1234596679101089",
        "digits=" + _digits.clone() + " expected=1234596679101089")
    end

type _AA05Pair is (Array[U8] ref, U8)

actor AA05Main
  let _sink: _LineSink
  let _runner: _Runner
  let _idx: USize

  new create(env: Env, runner: _Runner, idx: USize) =>
    _sink = _LineSink
    _runner = runner
    _idx = idx

    let local: (I64, U8) = (1, 2)
    let boxed: Any box = consume box local
    _show("local", boxed)

    let argument: (I64, U8) = (3, 4)
    _show("argument", consume box argument)

    _show("generic", _generic[(I64, U8)]((5, 6)))

    let nested: ((I64, U8), Bool) = ((7, 8), true)
    let boxed_nested: Any box = consume box nested
    match boxed_nested
    | ((let a: I64 box, let b: U8 box), let c: Bool box) =>
      _print("nested", a.string() + " " + b.string() + " " + c.string())
    else
      _print("nested", "wrong type")
    end

    let alias: _AA05Pair = ([9], 10)
    _show("alias", consume box alias)

    let branch: (I64, U8) = (11, 12)
    let joined: Any box =
      if env.args.size() > 0 then consume box branch else None end
    _show("branch", joined)

    // Do not reuse (U16 box, U32 box) elsewhere in this suite: only
    // `consume box only` reaches that tuple type.
    let only: (U16, U32) = (15, 16)
    let boxed_only: Any box = consume box only
    match boxed_only
    | (let a: Any box, let b: Any box) =>
      _print("only", _number(a) + " " + _number(b))
    else
      _print("only", "wrong type")
    end

    let sent: (String iso, U8) = (recover String .> append("13") end, 14)
    _receive(consume val sent)

  be _receive(a: Any val) =>
    match a
    | (let s: String val, let b: U8 val) =>
      _print("sent", s + " " + b.string())
    else
      _print("sent", "wrong type")
    end
    let exp: String =
      "local: 1 2\nargument: 3 4\ngeneric: 5 6\nnested: 7 8 true\n" +
      "alias: 9 10\nbranch: 11 12\nonly: 15 16\nsent: 13 14\n"
    _sink.finish(exp, _runner, _idx)

  fun _generic[A: Any #read](a: A): Any box =>
    consume box a

  fun _number(a: Any box): String =>
    match a
    | let x: U16 box => x.string()
    | let x: U32 box => x.string()
    else "wrong type" end

  fun _show(name: String, a: Any box) =>
    match a
    | (let x: I64 box, let y: U8 box) =>
      _print(name, x.string() + " " + y.string())
    | (let x: Array[U8] box, let y: U8 box) =>
      _print(name, try x(0)?.string() else "empty" end + " " + y.string())
    else
      _print(name, "wrong type")
    end

  fun _print(name: String, value: String) =>
    _sink.print(name + ": " + value)

class AA07Leaf

trait AA07Thing

class AA07Held is AA07Thing
  let leaf: AA07Leaf = AA07Leaf
  let data: Array[U64] = Array[U64].init(3, 64)

class AA07Other is AA07Thing

class AA07Unrelated

interface tag AA07Runs
  be run_aa07(x: (AA07Other tag | AA07Held val))

type AA07First is (AA07Unrelated val | AA07Thing tag)
type AA07Second is (AA07Thing tag | AA07Unrelated val)

actor AA07Worker[X: Any #send]
  let _main: AA07Main
  var _kept: Array[X] = Array[X]
  var _count: USize = 0

  new create(main: AA07Main) => _main = main

  be run_aa07(x: X) =>
    _count = _count + 1
    if _kept.size() > 100 then try _kept.shift()? end end
    _kept.push(consume x)

  be finish() =>
    _kept.clear()
    _main.finished(_count)

// Do not reorder: call runs.run_aa07 before next() so ponyc reaches
// AA07Runs before AA07Worker[AA07Second].
actor AA07Main
  let _sink: _LineSink
  let _runner: _Runner
  let _idx: USize
  let _worker: AA07Worker[AA07First]
  var _rounds: USize = 0

  new create(runner: _Runner, idx: USize) =>
    _sink = _LineSink
    _runner = runner
    _idx = idx
    _worker = AA07Worker[AA07First](this)
    let runs: AA07Runs = _worker
    runs.run_aa07(recover val AA07Held end)
    next()

  be next() =>
    AA07SendAsSecond(_worker)

  be finished(count: USize) =>
    _rounds = _rounds + 1
    if _rounds < 400 then
      next()
    else
      _sink.print(count.string() + " messages handled")
      _sink.finish("40001 messages handled\n", _runner, _idx)
    end

primitive AA07SendAsSecond
  fun apply(worker: AA07Worker[AA07First]) =>
    let second: AA07Worker[AA07Second] = worker
    var i: USize = 0
    while i < 100 do
      second.run_aa07(recover val AA07Held end)
      i = i + 1
    end
    second.finish()

class AA08C

actor AA08Receiver[X: #any*]
  let _sink: _LineSink
  new create(sink: _LineSink) => _sink = sink
  be apply(n: U32) => _sink.print("received " + n.string())
  be _sync(exp: String, runner: _Runner, idx: USize) =>
    _sink.finish(exp, runner, idx)

// Keep AA08First -> AA08Second -> AA08Third in order so ponyc reaches
// AA08Receiver[(None | AA08C iso^)] between the two equivalent types.
primitive AA08First
  fun apply(sink: _LineSink, exp: String, runner: _Runner, idx: USize) =>
    let r = AA08Receiver[(AA08C iso | None)](sink)
    let a: Any tag = r
    AA08Second(sink, a)
    r._sync(exp, runner, idx)

primitive AA08Second
  fun apply(sink: _LineSink, a: Any tag) =>
    match a
    | let w: AA08Receiver[(None | AA08C iso^)] tag => w(3)
    else
      sink.print("no match")
    end
    AA08Third(a)

primitive AA08Third
  fun apply(a: Any tag) =>
    match a
    | let w: AA08Receiver[(None | AA08C iso)] tag => w(4)
    end

class AA08Main
  new create(runner: _Runner, idx: USize) =>
    let exp: String = "no match\nreceived 4\n"
    AA08First(_LineSink, exp, runner, idx)

// Do not inline AA09UseLate: ponyc reaches AA09Early.run before linking
// AA09Early's equivalent types, and reaches AA09Late.run afterward.
actor AA09Early[A]
  let _sink: _LineSink
  let _exp: String
  let _runner: _Runner
  let _idx: USize
  new create(sink: _LineSink, exp: String, runner: _Runner, idx: USize) =>
    _sink = sink
    _exp = exp
    _runner = runner
    _idx = idx

  be run[B: Stringable val](x: B) =>
    _sink.print("early " + x.string())

  be finish() => AA09StartLate(_sink, _exp, _runner, _idx)

actor AA09Late[A]
  let _sink: _LineSink
  new create(sink: _LineSink) => _sink = sink

  be run[B: Stringable val](x: B) =>
    _sink.print("late " + x.string())

  be _sync(exp: String, runner: _Runner, idx: USize) =>
    _sink.finish(exp, runner, idx)

primitive AA09StartLate
  fun apply(sink: _LineSink, exp: String, runner: _Runner, idx: USize) =>
    let l = AA09Late[(U8 | None)](sink)
    AA09UseLate(l)
    l._sync(exp, runner, idx)

primitive AA09UseLate
  fun apply(late: AA09Late[(None | U8)]) =>
    late.run[U32](8)
    late.run[String]("text")

class AA09Main
  new create(runner: _Runner, idx: USize) =>
    let sink = _LineSink
    let exp: String = "early 7\nearly text\nlate 8\nlate text\n"
    let early: AA09Early[(None | U8)] =
      AA09Early[(U8 | None)](sink, exp, runner, idx)
    early.run[U32](7)
    early.run[String]("text")
    early.finish()

actor AA10Static[A]
  let _sink: _LineSink
  let _exp: String
  let _runner: _Runner
  let _idx: USize
  new create(sink: _LineSink, exp: String, runner: _Runner, idx: USize) =>
    _sink = sink
    _exp = exp
    _runner = runner
    _idx = idx
  be apply(x: String) =>
    _sink.print("static " + x)
    AA10Match(AA10Matched[(U8 | None)](_sink, _exp, _runner, _idx))

actor AA10Matched[A]
  let _sink: _LineSink
  let _exp: String
  let _runner: _Runner
  let _idx: USize
  new create(sink: _LineSink, exp: String, runner: _Runner, idx: USize) =>
    _sink = sink
    _exp = exp
    _runner = runner
    _idx = idx
  be apply(x: String) =>
    _sink.print("matched " + x)
    let made: AA10Sent[(None | U8)] =
      AA10Sent[(U8 | None)](_sink, _exp, _runner, _idx)
    made(7)

actor AA10Sent[A: Any val]
  let _sink: _LineSink
  let _exp: String
  let _runner: _Runner
  let _idx: USize
  new create(sink: _LineSink, exp: String, runner: _Runner, idx: USize) =>
    _sink = sink
    _exp = exp
    _runner = runner
    _idx = idx
  be apply(x: A) =>
    match x
    | let n: U8 => _sink.print("sent " + n.string())
    else
      _sink.print("sent something else")
    end
    _sink.finish(_exp, _runner, _idx)

primitive AA10Match
  fun apply(a: Any tag) =>
    match a
    | let m: AA10Matched[(None | U8)] tag => m("text")
    end

class AA10Main
  new create(runner: _Runner, idx: USize) =>
    let exp: String = "static text\nmatched text\nsent 7\n"
    let made: AA10Static[(None | U8)] =
      AA10Static[(U8 | None)](_LineSink, exp, runner, idx)
    made("text")

class val AA11A
class val AA11B

interface tag AA11Show
  be show_aa11(
    sink: _LineSink,
    next: (AA11Show | None),
    exp: String,
    runner: _Runner,
    idx: USize)

actor AA11W[X: Any val]
  let _name: String
  embed _log: Array[String] = _log.create()

  new create(name: String) => _name = name

  be f_aa11(p: (X, U8)) =>
    _log.push(
      match p
      | (let a: AA11A, let n: U8) => "A " + n.string()
      | (let b: AA11B, let n: U8) => "B " + n.string()
      else
        "wrong"
      end)

  be g(p: (X, (X | None)), n: U8) =>
    _log.push(
      match p
      | (let a: AA11A, let b: AA11B) => "A B " + n.string()
      | (let b: AA11B, let a: AA11A) => "B A " + n.string()
      | (let b: AA11B, None) => "B None " + n.string()
      else
        "wrong"
      end)

  be show_aa11(
    sink: _LineSink,
    next: (AA11Show | None),
    exp: String,
    runner: _Runner,
    idx: USize)
  =>
    for line in _log.values() do sink.print(_name + ": " + line) end

    match next
    | let s: AA11Show => s.show_aa11(sink, None, exp, runner, idx)
    else
      sink.finish(exp, runner, idx)
    end

interface tag AA11TakesA
  be f_aa11(p: (AA11A, U8))

class AA11Main
  new create(runner: _Runner, idx: USize) =>
    let sink = _LineSink
    let w1 = AA11W[(AA11A | AA11B)]("w1")
    let w2 = AA11W[(AA11B | AA11A)]("w2")

    for w in [as Any tag: w1; w2].values() do
      match w
      | let x: AA11W[(AA11B | AA11A)] =>
        x.f_aa11((AA11A, 1))
        x.g((AA11A, AA11B), 2)
        x.g((AA11B, None), 3)
      end

      match w
      | let x: AA11W[(AA11A | AA11B)] =>
        x.f_aa11((AA11B, 4))
        x.g((AA11B, AA11A), 5)
      end

      match w
      | let x: AA11TakesA => x.f_aa11((AA11A, 6))
      end
    end

    let exp: String =
      "w1: A 1\nw1: A B 2\nw1: B None 3\nw1: B 4\nw1: B A 5\nw1: A 6\n" +
      "w2: A 1\nw2: A B 2\nw2: B None 3\nw2: B 4\nw2: B A 5\nw2: A 6\n"
    w1.show_aa11(sink, w2, exp, runner, idx)

interface val AA12Make
  new val create()

trait tag AA12AcceptsMake
  be run[A: AA12Make val](out: OutStream)

trait tag AA12AcceptsAny
  be run[A: Any val](out: OutStream)

actor AA12OnlyMakes[T] is AA12AcceptsMake
  be run[A: AA12Make val](out: OutStream) =>
    A.create()
    out.print("made")
  be _sync(cb: {()} val) => cb()

actor AA12Both is (AA12AcceptsMake & AA12AcceptsAny)
  be run[A: Any val](out: OutStream) => None
  be _sync(cb: {()} val) => cb()

class val AA12Made
  new val create() => None

// Keep AA12First -> AA12Second -> AA12Third in order so ponyc reaches
// AA12First's intersection call before AA12OnlyMakes[(None | U8)].
primitive AA12First
  fun apply(out: OutStream, main: AA12Main) =>
    let only: AA12AcceptsMake = AA12OnlyMakes[(U8 | None)]
    let b_act = AA12Both
    let both: (AA12AcceptsMake & AA12AcceptsAny) = b_act
    both.run[U8](out)
    b_act._sync({() => main._actor_done()})
    AA12Second(out, main)

primitive AA12Second
  fun apply(out: OutStream, main: AA12Main) =>
    AA12Third(out, AA12OnlyMakes[(None | U8)], main)

primitive AA12Third
  fun apply(out: OutStream, only: AA12OnlyMakes[(U8 | None)], main: AA12Main)
  =>
    only.run[AA12Made](out)
    only._sync({() => main._actor_done()})

actor AA12Main
  let _sink: _LineSink
  let _exp: String
  let _runner: _Runner
  let _idx: USize
  var _pending: USize = 2

  new create(runner: _Runner, idx: USize) =>
    _sink = _LineSink
    _exp = "made\n"
    _runner = runner
    _idx = idx
    AA12First(_sink, this)

  be _actor_done() =>
    if _pending == 0 then
      _runner.late_error(_idx, "unexpected extra message")
      return
    end
    _pending = _pending - 1
    if _pending == 0 then
      _sink.finish(_exp, _runner, _idx)
    end

interface val AA13I1
  fun f_aa13(a: U8): U8

interface val AA13I2
  fun f_aa13(b: U8): U8

primitive AA13P is (AA13I1 & AA13I2)
  fun f_aa13(x: U8): U8 => x

class AA13Box[A: Any val]
  let a: A
  new create(a': A) => a = a'

primitive AA13Single[A: Any val]

actor AA13Cell[A: Any val]
  let _out: OutStream
  let _text: {(A): String} val

  new create(out: OutStream, text: {(A): String} val) =>
    _out = out
    _text = text

  be before(x: U64) => _out.print("before " + x.string())
  be put(x: A) => _out.print("put " + _text(x))
  be behind(x: U64) => _out.print("behind " + x.string())

  be _sync(sink: _LineSink, exp: String, runner: _Runner, idx: USize) =>
    sink.finish(exp, runner, idx)

type AA13Union[X: Any val] is (X | (AA13I1, U32))

primitive AA13Make
  fun box_of[X: Any val](x: X): AA13Box[AA13Union[X]] =>
    AA13Box[AA13Union[X]](x)

  fun nested[X: Any val](x: X): Any ref =>
    AA13Box[(AA13Union[X], U8)]((x, 1))

  fun cell[X: Any val](
    out: OutStream,
    text: {(AA13Union[X]): String} val)
    : AA13Cell[AA13Union[X]]
  =>
    AA13Cell[AA13Union[X]](out, text)

  fun same_primitive[X: Any val](): Bool =>
    let x: Any val = AA13Single[AA13Union[X]]
    let y: Any val = AA13Single[(AA13I1, U32)]
    x is y

class AA13Main
  new create(runner: _Runner, idx: USize) =>
    let sink = _LineSink
    let b: AA13Box[(AA13I1, U32)] = AA13Make.box_of[(AA13I2, U32)]((AA13P, 77))
    let v: (AA13Box[(AA13I1, U32)] | String) = b
    sink.print(
      match v
      | let c: AA13Box[(AA13I1, U32)] => "box " + c.a._2.string()
      | let s: String => "string"
      end)

    let x: Any ref = b
    match x
    | let c: AA13Box[(AA13I1, U32)] => sink.print("any " + c.a._2.string())
    else
      sink.print("else")
    end

    match AA13Make.nested[(AA13I2, U32)]((AA13P, 78))
    | let c: AA13Box[((AA13I1, U32), U8)] =>
      sink.print("nested " + c.a._1._2.string())
    else
      sink.print("else")
    end

    sink.print(AA13Make.same_primitive[(AA13I2, U32)]().string())

    let cell: AA13Cell[(AA13I1, U32)] = AA13Make.cell[(AA13I2, U32)](sink,
      {(t: AA13Union[(AA13I2, U32)]): String =>
        match t | (_, let n: U32) => n.string() end })
    cell.before(1)
    cell.put((AA13P, 79))
    cell.behind(2)
    let exp: String =
      "box 77\nany 77\nnested 78\ntrue\nbefore 1\nput 79\nbehind 2\n"
    cell._sync(sink, exp, runner, idx)

class AA14Counter
  var _n: U64 = 0

  fun ref inc(delta: U64) =>
    _n = _n + delta

  fun box value(): U64 =>
    _n

actor AA14State[DataStructure: Any #any]
  var _state: DataStructure

  new create(state: DataStructure iso) =>
    _state = consume state

  be update(fn: {(DataStructure ref)} val) =>
    iftype DataStructure <: Any ref then
      fn(_state)
    end

  be inspect(fn: {(DataStructure box)} val) =>
    iftype DataStructure <: Any #read then
      fn(_state)
    end

primitive AA14KeepVal
  fun pair[T](x: T val): (T val, T val) =>
    (x, x)

  fun narrow_iftype[T: Any #any, U: Any #any](u: U): (T val | None) =>
    iftype U <: T val then
      u
    else
      None
    end

  fun match_val[T: Any #any](x: Any val): Bool =>
    match x
    | let _: T val => true
    else
      false
    end

  fun cast_val[T: Any #any](x: Any val): T val ? =>
    x as T val

  fun match_arr_ref[T: Any #any](x: Any box): Bool =>
    match x
    | let _: Array[T ref] box => true
    else
      false
    end

  fun cast_arr_ref[T: Any #any](x: Any box): Array[T ref] box ? =>
    x as Array[T ref] box

actor AA14Main
  let _runner: _Runner
  let _idx: USize
  var _extra_ok: Bool = false

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx

    let c = recover iso AA14Counter end
    let st = AA14State[AA14Counter ref](consume c)
    st.update({(s: AA14Counter ref) => s.inc(19) })
    st.update({(s: AA14Counter ref) => s.inc(23) })

    let self: AA14Main tag = this
    st.inspect({(s: AA14Counter box) =>
      self.check_counter(s.value())
    })

    (let a, let b) = AA14KeepVal.pair[String ref]("ok")
    let pair_ok = (a == "ok") and (b == "ok")

    let taken_ok =
      match AA14KeepVal.narrow_iftype[String ref, String val]("hi")
      | let s: String val => s == "hi"
      else
        false
      end
    let untaken_ok =
      match AA14KeepVal.narrow_iftype[String ref, AA14Counter ref](AA14Counter)
      | None => true
      else
        false
      end
    let untaken_same_class_ok =
      match AA14KeepVal.narrow_iftype[AA14Counter ref,
        AA14Counter ref](AA14Counter)
      | None => true
      else
        false
      end
    let match_ok =
      AA14KeepVal.match_val[String ref]("yes") and
      (not AA14KeepVal.match_val[String ref](U64(1)))
    let cast_ok =
      try
        AA14KeepVal.cast_val[String ref]("cast")? == "cast"
      else
        false
      end
    let cast_fail_ok =
      try
        AA14KeepVal.cast_val[String ref](U64(1))?
        false
      else
        true
      end
    let arr_val: Array[String val] = Array[String val]
    let arr_ref: Array[String ref] = Array[String ref]
    let arr_match_ok =
      AA14KeepVal.match_arr_ref[String val](arr_ref) and
      (not AA14KeepVal.match_arr_ref[String val](arr_val))
    let arr_cast_ok =
      try
        AA14KeepVal.cast_arr_ref[String val](arr_ref)?
        true
      else
        false
      end
    let arr_cast_fail_ok =
      try
        AA14KeepVal.cast_arr_ref[String val](arr_val)?
        false
      else
        true
      end

    _extra_ok = pair_ok and taken_ok and untaken_ok and
      untaken_same_class_ok and match_ok and cast_ok and cast_fail_ok and
      arr_match_ok and arr_cast_ok and arr_cast_fail_ok

  be check_counter(actual: U64) =>
    _runner.done(
      _idx,
      (actual == 42) and _extra_ok,
      "expected 42 and extra_ok=true, got " + actual.string() +
      ", extra_ok=" + _extra_ok.string())

class AA15Loud
  new create() => None
  fun string(excited: Bool = false): String iso^ =>
    (if excited then "loud!" else "loud" end).clone()

class AA15Quiet
  new create() => None
  fun string(): String iso^ => "quiet".clone()

interface val AA15Go
  fun go_aa15(): U8

class val AA15G1
  new val create() => None
  fun go_aa15(x: U8 = 3): U8 => x

primitive AA15P
  fun all(x: (AA15Loud | AA15Quiet)): String =>
    match \exhaustive\ x
    | let s: Stringable box => s.string()
    end
  fun is_go[A: Any val](a: A): String =>
    iftype A <: AA15Go then a.go_aa15().string() else "no" end
  fun as_go(a: Any val): String =>
    try (a as AA15Go).go_aa15().string() else "no" end

actor AA15Sum
  let _sink: _LineSink
  let _exp: String
  let _runner: _Runner
  let _idx: USize
  var _sum: U8 = 0
  var _left: U8 = 5

  new create(sink: _LineSink, exp: String, runner: _Runner, idx: USize) =>
    _sink = sink
    _exp = exp
    _runner = runner
    _idx = idx

  be add(n: U8) =>
    if _left == 0 then
      _runner.late_error(_idx, "unexpected extra message")
      return
    end
    _sum = _sum + n
    _left = _left - 1
    if _left == 0 then
      _sink.print(_sum.string())
      _sink.finish(_exp, _runner, _idx)
    end

actor AA15Act
  let _out: AA15Sum
  new create(out: AA15Sum) => _out = out
  be go_aa15(x: U8 = 7) => _out.add(x)

actor AA15Act2
  let _out: AA15Sum
  new create(out: AA15Sum) => _out = out
  be go_aa15() => _out.add(20)

actor AA15Made
  let _n: U8

  new create(n: U8 = 4) => _n = n
  be tell_aa15(out: AA15Sum) => out.add(_n)

interface tag AA15Goes
  be go_aa15()

interface tag AA15Makes
  new tag create()
  be tell_aa15(out: AA15Sum)

primitive AA15Q
  fun make[A: AA15Makes tag](out: AA15Sum) => A.create().tell_aa15(out)
  fun send(a: (AA15Act | AA15Act2)) => a.go_aa15()
  fun via(a: AA15Goes) => a.go_aa15()

class AA15Main
  new create(runner: _Runner, idx: USize) =>
    let sink = _LineSink
    sink.print(AA15P.all(AA15Loud) + " " + AA15P.all(AA15Quiet))
    sink.print(AA15P.is_go[AA15G1](AA15G1) + " " + AA15P.is_go[U8](1))
    sink.print(AA15P.as_go(AA15G1) + " " + AA15P.as_go(U8(1)))
    let exp: String = "loud quiet\n3 no\n3 no\n58\n"
    let sum = AA15Sum(sink, exp, runner, idx)
    AA15Q.make[AA15Made](sum)
    AA15Q.send(AA15Act(sum))
    AA15Q.send(AA15Act2(sum))
    AA15Q.via(AA15Act(sum))
    AA15Q.via(AA15Act2(sum))

interface tag AA16Short
  be go_aa16()

actor AA16A
  let _out: OutStream
  new create(out: OutStream) => _out = out
  be go_aa16(x: U8 = 7) => _out.print(x.string())
  be _sync(cb: {()} val) => cb()

primitive AA16G
  fun g[T: AA16Short tag](t: T) => t.go_aa16()

actor AA16Main
  let _sink: _LineSink
  let _exp: String
  let _runner: _Runner
  let _idx: USize
  var _pending: USize = 2

  new create(runner: _Runner, idx: USize) =>
    _sink = _LineSink
    _exp = "7\n7\n"
    _runner = runner
    _idx = idx
    let me: AA16Main tag = this
    let a1 = AA16A(_sink)
    AA16G.g[AA16A](a1)
    a1._sync({() => me._actor_done()})
    let a2 = AA16A(_sink)
    let s: AA16Short = a2
    s.go_aa16()
    a2._sync({() => me._actor_done()})

  be _actor_done() =>
    if _pending == 0 then
      _runner.late_error(_idx, "unexpected extra message")
      return
    end
    _pending = _pending - 1
    if _pending == 0 then
      _sink.finish(_exp, _runner, _idx)
    end

class _AA17Fields
  let pair: (Array[U8] ref, U8) = ([1], 2)
  let nested: ((Array[U8] ref, Bool), Bool) = (([3], true), false)
  let text: (String iso, U8) = (recover String .> append("4") end, 5)

  fun returned(): Any box =>
    pair

class _AA17Generic[A: Any #read]
  let _pair: (A, U8)

  new create(a: A) =>
    _pair = (a, 6)

  fun returned(): Any box =>
    _pair

actor AA17Main
  let _sink: _LineSink
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _sink = _LineSink
    _runner = runner
    _idx = idx

    let fields: _AA17Fields box = _AA17Fields
    let boxed: Any box = fields.pair
    _show("box receiver", boxed)
    _show("argument", fields.pair)
    _show("returned", fields.returned())
    _show("generic", _AA17Generic[Array[U8]]([7]).returned())

    let boxed_nested: Any box = fields.nested
    match boxed_nested
    | ((let a: Array[U8] box, let b: Bool box), let c: Bool box) =>
      _print("nested", _first(a) + " " + b.string() + " " + c.string())
    else
      _print("nested", "wrong type")
    end

    let shared: _AA17Fields val = recover _AA17Fields end
    _receive(shared.text)

  be _receive(a: Any val) =>
    match a
    | (let s: String val, let b: U8 val) =>
      _print("val receiver", s + " " + b.string())
    else
      _print("val receiver", "wrong type")
    end
    let exp: String =
      "box receiver: 1 2\nargument: 1 2\nreturned: 1 2\ngeneric: 7 6\n" +
      "nested: 3 true false\nval receiver: 4 5\n"
    _sink.finish(exp, _runner, _idx)

  fun _first(a: Array[U8] box): String =>
    try a(0)?.string() else "empty" end

  fun _show(name: String, a: Any box) =>
    match a
    | (let x: Array[U8] box, let y: U8 box) =>
      _print(name, _first(x) + " " + y.string())
    else
      _print(name, "wrong type")
    end

  fun _print(name: String, value: String) =>
    _sink.print(name + ": " + value)

class AA18Main
  new create(runner: _Runner, idx: USize) =>
    let a = object
      var _n: I32 = 0
      new make() => _n = 1
      be exit(r: _Runner, i: USize) =>
        r.done(i, _n == 1, "n=" + _n.string() + " expected=1")
    end
    a.make().exit(runner, idx)

interface tag AA19Checker
  be check_aa19(extra: I32)

interface tag AA19PathChecker
  be go_aa19(to: AA19Checker, field_is_new: Bool)

class AA19Holder
  var b: Array[U8] iso = recover Array[U8] .> push(7) end

class AA19Keeper
  var p: (AA19PathChecker | None) = None
  fun ref keep(p': AA19PathChecker) => p = p'

class AA19Main
  new create(runner: _Runner, idx: USize) =>
    let buf: Array[U8] iso = recover Array[U8] .> push(1) .> push(2) end
    let other: Array[U8] iso = recover Array[U8] .> push(9) end
    let a = object
      let _runner: _Runner = runner
      let _idx: USize = idx
      // Keep n before buf so buf.size() reads the outer buf before the
      // field shadows it.
      let n: USize = buf.size()
      let buf: Array[U8] iso = consume buf
      let v: Array[U8] val =
        if n > 0 then consume val other else recover val Array[U8] end end

      be check_aa19(extra: I32) =>
        var code: I32 = extra
        if n == 2 then code = code or 1 end
        if buf.size() == 2 then code = code or 2 end
        if v.size() == 1 then code = code or 4 end
        buf.push(3)
        if buf.size() == 3 then code = code or 8 end
        _runner.done(_idx, code == 63, "code=" + code.string() + " expected=63")
    end

    let h = AA19Holder
    let k = AA19Keeper
    h.b = (k.keep(object
      let t: Array[U8] iso = consume h.b

      be go_aa19(to: AA19Checker, field_is_new: Bool) =>
        var extra: I32 = 0
        if (t.size() == 1) and (try t(0)? == 7 else false end) then
          extra = extra or 16
        end
        if field_is_new then extra = extra or 32 end
        to.check_aa19(extra)
    end); recover Array[U8] .> push(8) .> push(9) end)

    match k.p
    | let p: AA19PathChecker => p.go_aa19(a, h.b.size() == 2)
    end

class AA20Cell
  var n: U64 = 0
  new create() => None

class AA20Main
  new create(runner: _Runner, idx: USize) =>
    let k: U64 = 10
    var count: U64 = 0
    let a = object
      embed c: AA20Cell = AA20Cell
      let s: String ref = String .> append("ab")
      let j: U64 = k + 1
      let f: {(): U64} val = {()(k): U64 => k}
      let k: U64 = j + s.size().u64()
      let m: U64 = k + 1
      let me: Any tag = this
      let loc_method: String = __loc.method_name()
      let n: U64 = (count = 5; count)

      be check(outer_count: U64, r: _Runner, i: USize) =>
        c.n = 1
        var code: I32 = 0
        if (c.n == 1) and (s.size() == 2) then code = code or 1 end
        if j == 11 then code = code or 2 end
        if f() == 10 then code = code or 4 end
        if k == 13 then code = code or 8 end
        if m == 14 then code = code or 16 end
        if (me is this) and (loc_method == "create") then code = code or 32 end
        if (n == 5) and (outer_count == 0) then code = code or 64 end
        r.done(i, code == 127, "code=" + code.string() + " expected=127")
    end
    a.check(count, runner, idx)

type AA21Tuple is (
    (U32, String)
  | (U32, U32)
)

actor AA21Main
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    this.accept((0x39BF, 0x856D))

  be accept(t: AA21Tuple) =>
    _runner.done(_idx, true, "")

struct AA22Foo

class AA22Bar
  let f: AA22Foo = AA22Foo

actor AA22Main
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    inspect(recover AA22Bar end)

  be inspect(wrap: AA22Bar iso) =>
    _runner.done(_idx, true, "")

trait AA23Give
  fun give(a: I32 = 1): I32 => a

trait AA23Two
  fun two(): I32 => 2

class val AA23GiveAndTwo is (AA23Give & AA23Two)
class val AA23OnlyGive is AA23Give
class val AA23OnlyTwo is AA23Two

type AA23Both0 is (AA23Give val & AA23Two val)
type AA23Both1 is (AA23Both0 & AA23Both0)
type AA23Both2 is (AA23Both1 & AA23Both1)
type AA23Both3 is (AA23Both2 & AA23Both2)
type AA23Both4 is (AA23Both3 & AA23Both3)
type AA23Both5 is (AA23Both4 & AA23Both4)
type AA23Both6 is (AA23Both5 & AA23Both5)
type AA23Both7 is (AA23Both6 & AA23Both6)
type AA23Both8 is (AA23Both7 & AA23Both7)
type AA23Both9 is (AA23Both8 & AA23Both8)
type AA23Both10 is (AA23Both9 & AA23Both9)
type AA23Both11 is (AA23Both10 & AA23Both10)
type AA23Both12 is (AA23Both11 & AA23Both11)
type AA23Both13 is (AA23Both12 & AA23Both12)
type AA23Both14 is (AA23Both13 & AA23Both13)
type AA23Both15 is (AA23Both14 & AA23Both14)
type AA23Both16 is (AA23Both15 & AA23Both15)
type AA23Both17 is (AA23Both16 & AA23Both16)
type AA23Both18 is (AA23Both17 & AA23Both17)
type AA23Both19 is (AA23Both18 & AA23Both18)
type AA23Both20 is (AA23Both19 & AA23Both19)
type AA23Both21 is (AA23Both20 & AA23Both20)
type AA23Both22 is (AA23Both21 & AA23Both21)
type AA23Both23 is (AA23Both22 & AA23Both22)
type AA23Both24 is (AA23Both23 & AA23Both23)
type AA23Both25 is (AA23Both24 & AA23Both24)
type AA23Both26 is (AA23Both25 & AA23Both25)
type AA23Both27 is (AA23Both26 & AA23Both26)
type AA23Both28 is (AA23Both27 & AA23Both27)
type AA23Both29 is (AA23Both28 & AA23Both28)
type AA23Both30 is (AA23Both29 & AA23Both29)
type AA23Both31 is (AA23Both30 & AA23Both30)
type AA23Both32 is (AA23Both31 & AA23Both31)
type AA23Both33 is (AA23Both32 & AA23Both32)
type AA23Both34 is (AA23Both33 & AA23Both33)
type AA23Both35 is (AA23Both34 & AA23Both34)
type AA23Both36 is (AA23Both35 & AA23Both35)
type AA23Both37 is (AA23Both36 & AA23Both36)
type AA23Both38 is (AA23Both37 & AA23Both37)
type AA23Both39 is (AA23Both38 & AA23Both38)
type AA23Both40 is (AA23Both39 & AA23Both39)

type AA23Either0 is (AA23OnlyGive | AA23OnlyTwo)
type AA23Either1 is (AA23Either0 | AA23Either0)
type AA23Either2 is (AA23Either1 | AA23Either1)
type AA23Either3 is (AA23Either2 | AA23Either2)
type AA23Either4 is (AA23Either3 | AA23Either3)
type AA23Either5 is (AA23Either4 | AA23Either4)
type AA23Either6 is (AA23Either5 | AA23Either5)
type AA23Either7 is (AA23Either6 | AA23Either6)
type AA23Either8 is (AA23Either7 | AA23Either7)
type AA23Either9 is (AA23Either8 | AA23Either8)
type AA23Either10 is (AA23Either9 | AA23Either9)
type AA23Either11 is (AA23Either10 | AA23Either10)
type AA23Either12 is (AA23Either11 | AA23Either11)
type AA23Either13 is (AA23Either12 | AA23Either12)
type AA23Either14 is (AA23Either13 | AA23Either13)
type AA23Either15 is (AA23Either14 | AA23Either14)
type AA23Either16 is (AA23Either15 | AA23Either15)
type AA23Either17 is (AA23Either16 | AA23Either16)
type AA23Either18 is (AA23Either17 | AA23Either17)
type AA23Either19 is (AA23Either18 | AA23Either18)
type AA23Either20 is (AA23Either19 | AA23Either19)
type AA23Either21 is (AA23Either20 | AA23Either20)
type AA23Either22 is (AA23Either21 | AA23Either21)
type AA23Either23 is (AA23Either22 | AA23Either22)
type AA23Either24 is (AA23Either23 | AA23Either23)
type AA23Either25 is (AA23Either24 | AA23Either24)
type AA23Either26 is (AA23Either25 | AA23Either25)
type AA23Either27 is (AA23Either26 | AA23Either26)
type AA23Either28 is (AA23Either27 | AA23Either27)
type AA23Either29 is (AA23Either28 | AA23Either28)
type AA23Either30 is (AA23Either29 | AA23Either29)
type AA23Either31 is (AA23Either30 | AA23Either30)
type AA23Either32 is (AA23Either31 | AA23Either31)
type AA23Either33 is (AA23Either32 | AA23Either32)
type AA23Either34 is (AA23Either33 | AA23Either33)
type AA23Either35 is (AA23Either34 | AA23Either34)
type AA23Either36 is (AA23Either35 | AA23Either35)
type AA23Either37 is (AA23Either36 | AA23Either36)
type AA23Either38 is (AA23Either37 | AA23Either37)
type AA23Either39 is (AA23Either38 | AA23Either38)
type AA23Either40 is (AA23Either39 | AA23Either39)

class AA23Fields
  var _both: AA23Both40
  var _either: AA23Either40

  new create(both: AA23Both40, either: AA23Either40) =>
    _both = both
    _either = either

  fun call_field(): I32 =>
    _both.give() + _both.two()

  fun match_viewpoints(
    both: this->AA23Both40,
    either: box->AA23Either40
  ): I32 =>
    match either
    | let g: AA23OnlyGive => g.give(20)
    | let t: AA23OnlyTwo => both.two()
    end

class AA23Generic[T: AA23Both40]
  fun call_constraint(x: T): I32 => x.give(40)

actor AA23Main
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    let fields = AA23Fields(AA23GiveAndTwo, AA23OnlyGive)
    var total = fields.call_field()

    let maybe: (AA23Both40 | None) = AA23GiveAndTwo
    match maybe
    | let b: AA23Both40 => total = total + b.give(10)
    end

    let either: AA23Either40 = AA23OnlyTwo
    try total = total + (either as AA23OnlyTwo).two() end

    let pair: (AA23Both40, AA23Either40) = (AA23GiveAndTwo, AA23OnlyGive)
    match pair
    | (let b: AA23Both40, let g: AA23OnlyGive) =>
      total = total + fields.match_viewpoints(b, g)
    end

    let recovered = recover val pair._1 end
    total = total + AA23Generic[AA23Both40].call_constraint(recovered)

    let lambda = {(b: AA23Both40): I32 => b.give(78) + recovered.two() }
    total = total + lambda(AA23GiveAndTwo)
    finish(recovered, total)

  be finish(both: AA23Both40, total: I32) =>
    let res = total + both.give(7)
    _runner.done(_idx, res == 162, "res=" + res.string() + " expected=162")

class AA24Main
  new create(runner: _Runner, idx: USize) =>
    let checker = AA24Checker(runner, idx)
    checker.check_u32(U32(12345))
    checker.check_f32(F32(2.5))
    checker.check_bool(true)
    checker.done()

actor AA24Checker
  let _runner: _Runner
  let _idx: USize
  var _ok: Bool = true

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx

  be check_u32(x: (U32 | None)) =>
    match x
    | let v: U32 => if v != 12345 then _ok = false end
    else _ok = false
    end

  be check_f32(x: (F32 | None)) =>
    match x
    | let v: F32 => if v != F32(2.5) then _ok = false end
    else _ok = false
    end

  be check_bool(x: (Bool | None)) =>
    match x
    | let v: Bool => if v != true then _ok = false end
    else _ok = false
    end

  be done() =>
    _runner.done(_idx, _ok, "tagged-ptr mismatch")

trait AA25T
  fun read(): U8 =>
    let y: U8 = 1
    y

  fun param(y: U8): U8 => y

  fun captured_by_match(a: (U8 | None)): U8 =>
    match a
    | let y: U8 => y
    else
      0
    end

  fun captured(): String =>
    let name = "local"
    let l = {()(name): String => name}
    let o =
      object
        let n: String = name
        fun apply(): String => n
      end
    l() + o()

trait AA25S is AA25T

class AA25C is AA25S
  fun y(): U8 => 2
  fun name(): String => "method"

trait AA25G[A: Any val]
  fun f(): U8 => 0
  fun f(): U8 iftype A <: U32 val =>
    let g: U8 = 7
    g

class AA25D[A: Any val] is AA25G[A]
  fun g(): U8 => 9

actor AA25E is AA25T
  be y() => None
  be run(main: AA25Main, code: I32) => main.finish(code, read())

actor AA25Main
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    var code: I32 = 1
    if (AA25C.read() != 1) or (AA25C.y() != 2) or (AA25C.param(5) != 5)
      or (AA25C.captured_by_match(6) != 6)
    then
      code = code or 2
    end
    if (AA25C.captured() != "locallocal") or (AA25C.name() != "method") then
      code = code or 4
    end
    if (AA25D[U32].f() != 7) or (AA25D[U8].f() != 0) or
      (AA25D[U32].g() != 9) then
      code = code or 8
    end
    let o = object is AA25T fun y(): U8 => 2 end
    if (o.read() != 1) or (o.y() != 2) then code = code or 32 end
    AA25E.run(this, code)

  be finish(code: I32, read: U8) =>
    let res = if read != 1 then code or 16 else code end
    _runner.done(_idx, res == 1, "code=" + res.string() + " expected=1")

type _AA26Pair is (U64, U64)
type _AA26Middle is _AA26Pair

actor AA26Helper
  let _runner: _Runner
  let _idx: USize
  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
  be receive(x: _AA26Middle) =>
    _runner.done(_idx, true, "")

class AA26Main
  new create(runner: _Runner, idx: USize) =>
    let h = AA26Helper(runner, idx)
    h.receive((U64(1), U64(2)))

type _AA27Pair is (U64, U64)
type _AA27Middle is _AA27Pair

actor AA27Helper
  let _runner: _Runner
  let _idx: USize
  var _seen: USize = 0
  var _ok: Bool = true
  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
  be receive(x: (U64, U64)) =>
    if (x._1 + x._2) != 3 then _ok = false end
    _seen = _seen + 1
    if _seen == 2 then
      _runner.done(_idx, _ok, "tuple sum mismatch")
    elseif _seen > 2 then
      _runner.late_error(_idx, "unexpected extra message")
    end

class AA27Main
  new create(runner: _Runner, idx: USize) =>
    let single: _AA27Pair = (U64(1), U64(2))
    let chained: _AA27Middle = (U64(1), U64(2))
    let h = AA27Helper(runner, idx)
    h.receive(chained)
    h.receive(single)

trait tag AA28Target[A: #any*]
  be put(p: (String, U8))

actor AA28Sink[A: #any*] is AA28Target[A]
  let _out: OutStream

  new create(out: OutStream) =>
    _out = out

  be put(p: ((String | None), U8)) =>
    match p._1
    | let s: String => _out.print(s)
    end

  be _sync(cb: {()} val) => cb()

class AA28Holder[A: Any #send]
  let sink: AA28Sink[A^]

  new create(out: OutStream) =>
    sink = AA28Sink[A^](out)

// Do not reorder: reach AA28Holder[String iso] before later().
actor AA28Main
  let _sink: _LineSink
  let _exp: String
  let _runner: _Runner
  let _idx: USize
  var _pending: USize = 2

  new create(runner: _Runner, idx: USize) =>
    _sink = _LineSink
    _exp = "direct\ntrait\n"
    _runner = runner
    _idx = idx
    let me: AA28Main tag = this
    let h_sink = AA28Holder[String iso](_sink).sink
    h_sink.put((None, 1))
    h_sink._sync({() => me._actor_done()})
    later(_sink, me)

  fun later(out: OutStream, me: AA28Main tag) =>
    let s = AA28Sink[String iso](out)
    s.put(("direct", 1))
    let t: AA28Target[String iso] = s
    t.put(("trait", 2))
    s._sync({() => me._actor_done()})

  be _actor_done() =>
    if _pending == 0 then
      _runner.late_error(_idx, "unexpected extra message")
      return
    end
    _pending = _pending - 1
    if _pending == 0 then
      _sink.finish(_exp, _runner, _idx)
    end

class AA29X

trait AA29Named[A: #any*]
  fun name(): String

class AA29K[A: #any*] is AA29Named[A]
  fun name(): String => "K"

class AA29L[A: #any*] is AA29Named[A]
  fun name(): String => "L"

actor AA29Act[A: #any*] is AA29Named[A]
  fun name(): String => "Act"
  be run() => None

primitive AA29P[A: #any*] is AA29Named[A]
  fun name(): String => "P"

struct AA29S[A: #any*]
  var x: U8 = 0

class AA29M[A: #any*]

interface AA29HasSize[A: #any*]
  fun size_aa29(x: AA29M[A] box): USize

class AA29Q[A: #any*]
  fun size_aa29(x: AA29M[A] box): USize => 7

class AA29First
  var class_first: (AA29K[AA29X iso^] | None) = None
  var trait_second: (AA29Named[AA29X iso] | None) = None
  var tuple_first: (AA29K[AA29X iso^], U8) = (AA29K[AA29X iso^], 0)
  var union_second: (((AA29K[AA29X iso], U8) | (AA29L[AA29X iso], U8)) | None) =
    None
  var one_tuple: ((AA29K[AA29X iso], U8) | None) = None
  var struct_first: (AA29S[AA29X iso^], U8) = (AA29S[AA29X iso^], 0)
  var struct_second: (((AA29S[AA29X iso], U8) | (AA29S[AA29X iso], U16)) |
    None) = None
  var interface_first: (AA29HasSize[AA29X iso^] | None) = None
  var class_second: (AA29Q[AA29X iso] | None) = None

// Do not reorder or remove: keep _first so ponyc reaches AA29First's
// fields before the types in AA29Main.create.
class AA29Main
  var _check: I32 = 0
  var _fail_at: I32 = 0
  let _first: AA29First = AA29First

  new create(runner: _Runner, idx: USize) =>
    trait_in_union(AA29K[AA29X iso^], "K")
    trait_in_union(AA29L[AA29X iso^], "L")
    trait_in_union(AA29P[AA29X iso^], "P")

    let actor_or_none: (AA29Named[AA29X iso^] tag | None) = AA29Act[AA29X iso^]
    check(
      match actor_or_none |
        let n: AA29Named[AA29X iso^] tag => true else false end)

    let any: Any ref = AA29L[AA29X iso^]
    check(match any |
      let n: AA29Named[AA29X iso^] => n.name() == "L" else false end)

    let k: AA29K[AA29X iso^] = AA29K[AA29X iso^]
    let a: ((AA29K[AA29X iso^], U8) | (AA29L[AA29X iso^], U8) | None) = (k, 1)
    let b: ((AA29K[AA29X iso^], U8) | (AA29L[AA29X iso^], U8) | None) = (k, 1)
    let c: ((AA29K[AA29X iso^], U8) | (AA29L[AA29X iso^], U8) | None) =
      (AA29K[AA29X iso^], 1)
    check(a is b)
    check(a isnt c)
    check((digestof a) == (digestof b))
    check(
      match a
      | (let k': AA29K[AA29X iso^], let n: U8) => (k' is k) and (n == 1)
      else false end)

    let one: ((AA29K[AA29X iso^], U8) | None) = (k, 1)
    let same: ((AA29K[AA29X iso^], U8) | None) = (k, 1)
    check(one is same)

    let s: AA29S[AA29X iso^] = AA29S[AA29X iso^]
    let sa: ((AA29S[AA29X iso^], U8) | (AA29S[AA29X iso^], U16) | None) =
      (s, U8(1))
    let sb: ((AA29S[AA29X iso^], U8) | (AA29S[AA29X iso^], U16) | None) =
      (s, U8(1))
    check(sa is sb)
    check(
      match sa
      | (let s': AA29S[AA29X iso^], let n: U8) => (s' is s) and (n == 1)
      else false end)

    let q: Any ref = AA29Q[AA29X iso^]
    check(
      match q
      | let h: AA29HasSize[AA29X iso^] => h.size_aa29(AA29M[AA29X iso^]) == 7
      else false end)
    runner.done(idx, _fail_at == 0, "failed check " + _fail_at.string())

  fun ref trait_in_union(n: (AA29Named[AA29X iso^] box | None), name: String) =>
    check(
      match n |
        let n': AA29Named[AA29X iso^] box => n'.name() == name else false end)

  fun ref check(ok: Bool) =>
    _check = _check + 1

    if (not ok) and (_fail_at == 0) then
      _fail_at = _check
    end

trait tag AA30A
  be number(x: U8 iso)
  be tuple(x: (U8 iso, String))

trait tag AA30B
  be number(x: U8 val)
  be tuple(x: (U8 val, String))

actor AA30C is (AA30A & AA30B)
  let _runner: _Runner
  let _idx: USize
  var _sum: U32 = 0

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx

  be number(x: U8 tag) =>
    _sum = _sum + 1

  be tuple(x: (U8 tag, String)) =>
    _runner.done(
      _idx,
      (_sum == 1) and (x._2 == "text"),
      "sum=" + _sum.string() + " text=" + x._2)

class AA30Main
  new create(runner: _Runner, idx: USize) =>
    let both: (AA30B & AA30A) = AA30C(runner, idx)
    both.number(U8(3))
    both.tuple((U8(4), "text"))

interface val AA31I1
  fun f_aa31(): U8
interface val AA31I2
  fun f_aa31(): U8
  fun g_aa31(): U8

primitive AA31Two is (AA31I1 & AA31I2)
  fun f_aa31(): U8 => 1
  fun g_aa31(): U8 => 2
primitive AA31One is AA31I1
  fun f_aa31(): U8 => 3

class AA31C
  var n: U64
  new create(n': U64) => n = n'

primitive AA31Twice[X: Any val]
  fun apply(a: Array[(X | (U64, U8))]): String =>
    try
      match a(0)?
      | (let n: U64, let b: U8) => n.string() + "," + b.string()
      else "else"
      end
    else "error" end

class AA31Holder
  let a: Array[((AA31C ref, U8) | (AA31C val, U8))] = a.create()
  let i: Array[((AA31C iso, U8) | (AA31C val, U8))] = i.create()
  fun ref add(c: AA31C ref) => a.push((c, 1))
  fun ref addv(c: AA31C val) => a.push((c, 2)); i.push((c, 3))
  fun ref addi(c: AA31C iso) => i.push((consume c, 4))
  fun sum(): U64 =>
    var s: U64 = 0
    for t in a.values() do
      match t | (let c: AA31C box, let k: U8) => s = (s * 10) +
        (c.n * k.u64()) end
    end
    s
  fun kinds(): String =>
    let s = String
    for t in i.values() do
      match t | (_, let k: U8) => s.append(k.string()) end
    end
    s.clone()

trait AA31Kind[A: Any #any]
  fun kind(): String => "other"
  fun kind(): String iftype A <: Array[(AA31C val, U8)] => "val"
  fun branch(): String =>
    iftype A <: Array[(AA31C val, U8)] then "val" else "other" end
class AA31K[A: Any #any] is AA31Kind[A]
  new create() => None

type AA31Words is ((U8 ref, U32) | (U8 val, U32))
type AA31WordOrNone is ((U8, (U16 | None)) | (U8, U16) | (U8, None))

interface tag AA31Receives
  be take_aa31(t: (AA31I1, U32))
  be two_aa31(t: ((AA31I2, U8) | (AA31I1, U8)), k: U8)
actor AA31Receiver
  let _out: OutStream
  new create(out: OutStream) => _out = out
  be take_aa31(t: ((AA31I2, U32) | (AA31I1, U32))) =>
    match t
    | (let i: AA31I1, let n: U32) =>
      _out.print("took " + i.f_aa31().string() + "," + n.string())
    end

  be two_aa31(t: (AA31I1, U8), k: U8) =>
    _out.print("two " + t._1.f_aa31().string() + "," + t._2.string() + ","
      + k.string())

  be _sync(sink: _LineSink, exp: String, runner: _Runner, idx: USize) =>
    sink.finish(exp, runner, idx)

primitive AA31Partial
  fun f_aa31(t: ((AA31I2, U32) | (AA31I1, U32)), u: U32): U32 =>
    match t | (_, let n: U32) => n + u end

  fun pair[A: Any val, B: Any val](a: A, b: B): ((A, U8) | (B, U8)) => (a, 9)

class AA31Main
  new create(runner: _Runner, idx: USize) =>
    let sink = _LineSink
    let o: OutStream = sink
    let tw: Array[(U64, U8)] = [(7, 8)]
    o.print(AA31Twice[(U64, U8)](tw))
    let h: AA31Holder ref = AA31Holder
    h.add(AA31C(3)); h.addv(recover AA31C(4) end); h.addi(recover AA31C(5) end)
    o.print(h.sum().string() + " " + h.kinds())
    let k_val = AA31K[Array[(AA31C val, U8)]]
    let k_union = AA31K[Array[((AA31C ref, U8) | (AA31C val, U8))]]
    o.print(k_val.kind() + " " + k_union.kind() + " " + k_val.branch() + " "
      + k_union.branch())
    let w: Array[AA31Words] = [(U8(1), 2)]
    let w': Array[AA31Words] box = w
    try
      match w'(0)?
      | (let a: U8 box, let b: U32) => o.print((a.u32() + b).string())
      end
    end
    let wn: Array[AA31WordOrNone] = [(1, 2); (3, None)]
    for x in wn.values() do
      match x
      | (let a: U8, let b: U16) => o.print(a.string() + "," + b.string())
      | (let a: U8, None) => o.print(a.string() + ",None")
      end
    end
    let p = AA31Partial~f_aa31((AA31One, 10))
    o.print(p(5).string())
    match AA31Partial.pair[AA31Two, AA31I1](AA31Two, AA31One)
    | (let i: AA31I1, let n: U8) =>
      o.print(i.f_aa31().string() + "," + n.string())
    end
    match AA31Partial.pair[U8, U16](1, 2)
    | (let i: U8, let n: U8) => o.print("U8 " + i.string())
    | (let i: U16, let n: U8) => o.print("U16")
    end

    let r = AA31Receiver(sink)
    let r': AA31Receives = r
    r'.take_aa31((AA31One, 1))
    r'.take_aa31((AA31Two, 2))
    r'.two_aa31((AA31Two, 3), 4)
    r'.two_aa31((AA31One, 5), 6)
    let exp: String =
      "7,8\n38 34\nval other val other\n3\n1,2\n3,None\n15\n1,9\nU8 1\n" +
      "took 3,1\ntook 1,2\ntwo 1,3,4\ntwo 3,5,6\n"
    r._sync(sink, exp, runner, idx)
