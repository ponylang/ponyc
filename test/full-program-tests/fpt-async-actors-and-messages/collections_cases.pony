use "collections"

class AA04C
  new create() => None

class AA04D
  new create(x: U8 = 0) => None

struct AA04S
  new create() => None

primitive AA04P
  new create() => None

actor AA04A
  new create() => None

primitive AA04Make
  fun apply(out: OutStream): AA04C =>
    out.print("Make ran")
    AA04C

class AA04Holder
  let map: Map[String, U8] = map.create()
  var list: Array[U8] = list.create()
  embed set: Set[U8] = set.create()

class AA04Embedder
  embed c: AA04C

  new create(out: OutStream) =>
    c = (out.print("embed constructor"); AA04C).create()

class AA04Box2
  new create() => None

interface AA04HasC
  fun box c_aa04(): this->AA04Made ref

class AA04Made
  let s: String
  new create() => s = "made"
  new other() => s = "other"

class AA04Source
  let _made: AA04Made = AA04Made.other()
  let _out: OutStream

  new create(out: OutStream) => _out = out

  fun box c_aa04(): this->AA04Made ref =>
    _out.print("receiver through a viewpoint")
    _made

class AA04Main
  new create(runner: _Runner, idx: USize) =>
    let sink = _LineSink
    (sink.print("class constructor"); AA04C).create()
    (sink.print("constructor with an argument"); AA04D).create(3)
    (sink.print("primitive constructor"); AA04P).create()
    (sink.print("actor constructor"); AA04A).create()
    (sink.print("Pointer.create"); Pointer[U8]).create()
    (sink.print("NullablePointer.none"); NullablePointer[AA04S].none()).none()
    (sink.print("Platform call"); Platform).linux()
    AA04Make(sink).create()
    AA04Embedder(sink)
    let holder = AA04Holder
    (sink.print("field of a receiver"); holder).map.create()
    sink.print((holder.map.size() + holder.list.size() + holder.set.size())
      .string())

    let local: Map[String, U8] ref = local.create()
    var local_var: Array[U8] ref = local_var.create()
    sink.print((local.size() + local_var.size()).string())

    var x: String iso = recover String end
    let a: String iso = consume x
    (x = recover String end; AA04Box2).create()
    let v: String val = consume a
    let b: String iso = consume x
    sink.print("same=" + (v is b).string())

    sink.print(made[(AA04Source ref | AA04Source val)](AA04Source(sink)))
    let exp: String =
      "class constructor\nconstructor with an argument\n" +
      "primitive constructor\nactor constructor\nPointer.create\n" +
      "NullablePointer.none\nPlatform call\nMake ran\nembed constructor\n" +
      "field of a receiver\n0\n0\nsame=false\n" +
      "receiver through a viewpoint\nmade\n"
    sink.finish(exp, runner, idx)

  fun made[T: AA04HasC #read](x: T): String =>
    x.c_aa04().create().s

class iso _AA06Data
  let name: String
  let values: Array[String] = Array[String]

  new iso create(name': String) =>
    name = name'
    for i in Range[USize].till(0, 3) do values.push(name' + i.string()) end

  fun box string(): String =>
    name + " " + ",".join(values.values())

trait tag _AA06Receiver
  be take(done: _AA06Done, a: U32, d: _AA06Data iso = _AA06Data("trait"))

trait tag _AA06Made
  new tag create(done: _AA06Done, d: _AA06Data iso = _AA06Data("trait"))

actor _AA06X is _AA06Receiver
  new create() => None
  be take(done: _AA06Done, a: U32, d: _AA06Data iso = _AA06Data("X")) =>
    let d': _AA06Data val = consume d
    done(a, "take " + d'.string())

actor _AA06Y is _AA06Receiver
  new create() => None
  be take(done: _AA06Done, a: U32, d: (_AA06Data iso | None) = None) =>
    done(a, "take " +
      match consume d | let x: _AA06Data val => x.name else "none" end)

primitive _AA06Z is _AA06Receiver
  fun tag take(done: _AA06Done, a: U32, d: _AA06Data iso = _AA06Data("Z")) =>
    let d': _AA06Data val = consume d
    done(a, "fun " + d'.name)

actor _AA06MadeX is _AA06Made
  new create(done: _AA06Done, d: _AA06Data iso = _AA06Data("made X")) =>
    let d': _AA06Data val = consume d
    done(5, d'.string())

actor _AA06Done
  let _sink: _LineSink
  let _exp: String
  let _runner: _Runner
  let _idx: USize
  let _lines: Array[String] = Array[String].init("", 7)
  var _waiting: USize = 7
  var _same_set: Bool = false
  var _same_ok: Bool = false

  new create(sink: _LineSink, exp: String, runner: _Runner, idx: USize) =>
    _sink = sink
    _exp = exp
    _runner = runner
    _idx = idx

  be apply(index: U32, line: String) =>
    if _waiting == 0 then
      _runner.late_error(_idx, "unexpected extra message")
      return
    end
    try _lines(index.usize())? = line end
    _waiting = _waiting - 1
    _maybe_finish()

  be set_same(same: Bool) =>
    _same_ok = same
    _same_set = true
    _maybe_finish()

  fun ref _maybe_finish() =>
    if (_waiting == 0) and _same_set then
      if not _same_ok then
        _runner.done(_idx, false, "chaining .> did not return receiver")
      else
        for l in _lines.values() do _sink.print(l) end
        _sink.finish(_exp, _runner, _idx)
      end
    end

primitive _AA06Make[A: _AA06Made tag]
  fun apply(done: _AA06Done) => A.create(done)

class AA06Main
  new create(runner: _Runner, idx: USize) =>
    let sink = _LineSink
    let exp: String =
      "take X X0,X1,X2\ntake none\nfun Z\ntake X X0,X1,X2\ntake given\n" +
      "made X made X0,made X1,made X2\ntake X X0,X1,X2\n"
    let done = _AA06Done(sink, exp, runner, idx)
    let x: _AA06Receiver = _AA06X
    x.take(done, 0)
    let y: (_AA06X | _AA06Y) = _AA06Y
    y.take(done, 1)
    let z: _AA06Receiver = _AA06Z
    z.take(done, 2)
    let xy: (_AA06X | _AA06Y) = _AA06X
    xy.take(done, 3)
    y.take(done, 4, _AA06Data("given"))
    _AA06Make[_AA06MadeX](done)
    let same = (x .> take(done, 6)) is x
    done.set_same(same)
