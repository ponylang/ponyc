type GS01Turn[X: #any*, Y: #any*] is (None | X! | Array[GS01Turn[Y, X]])

class GS01B
  let text: String

  new iso create(n: USize) =>
    text = recover val "payload-" + n.string() end

// Do not reorder or remove: keep unread _aliased first so ponyc reaches
// GS01Turn[U8, GS01B iso] before GS01Turn[U8, GS01B iso^].
actor GS01Main
  let _aliased: Array[GS01Turn[U8, GS01B iso]] = Array[GS01Turn[U8, GS01B iso]]
  let _held: Array[Array[GS01Turn[U8, GS01B iso^]]] =
    Array[Array[GS01Turn[U8, GS01B iso^]]]
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    var i: USize = 0
    while i < 500 do
      let inner = Array[GS01Turn[GS01B iso^, U8]]
      inner.push(GS01B(i))
      let a = Array[GS01Turn[U8, GS01B iso^]]
      a.push(inner)
      _held.push(a)
      i = i + 1
    end
    churn(5)

  be churn(n: USize) =>
    let junk = Array[String]
    var i: USize = 0
    while i < 20000 do
      junk.push(recover val "garbage-" + i.string() end)
      i = i + 1
    end
    @pony_triggergc(@pony_ctx())
    if n > 0 then churn(n - 1) else check() end

  be check() =>
    var good: USize = 0
    var i: USize = 0
    for a in _held.values() do
      try
        match a.pop()?
        | let inner: Array[GS01Turn[GS01B iso^, U8]] =>
          match inner.pop()?
          | let b: GS01B iso =>
            if b.text == ("payload-" + i.string()) then good = good + 1 end
          end
        end
      end
      i = i + 1
    end
    _runner.done(
      _idx, good == 500, "good=" + good.string() + " expected=500")

// Do not rename y: GS02P.churn, GS02Main.local, and GS02Main.param must
// share the identifier y so the default-argument local collides with the
// caller's GC root.
primitive GS02P
  fun churn(x: USize = (
    let y = USize(7)
    @pony_triggergc(@pony_ctx())
    let keep = Array[Array[U64]]
    var i: USize = 0
    while i < 1000 do
      keep.push(Array[U64].init(0, 8))
      i = i + 1
    end
    y + keep.size())): USize
  =>
    x

actor GS02Main
  let _runner: _Runner
  let _idx: USize
  var _wrong: I32 = 0

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    local()
    param(recover Array[U64].init(42, 8) end)

  be local() =>
    let y = Array[U64].init(42, 8)
    let r = GS02P.churn()
    check(y, r)

  be param(y: Array[U64] iso) =>
    let r = GS02P.churn()
    check(consume y, r)
    _after_gc()

  be _after_gc() =>
    _runner.done(_idx, _wrong == 0, "wrong=" + _wrong.string())

  fun ref check(y: Array[U64] box, r: USize) =>
    try
      if (y(0)? != 42) or (y(7)? != 42) or (r != 1007) then
        _wrong = _wrong + 1
      end
    else
      _wrong = _wrong + 1
    end

trait GS03Item
  fun number(): U64

class GS03Tree is GS03Item
  let _leaves: Array[GS03Leaf] = Array[GS03Leaf]

  new iso create(n: U64) =>
    _leaves.push(GS03Leaf(n))
    _leaves.push(GS03Leaf(n * 10))

  fun ref grow(n: U64) => _leaves.push(GS03Leaf(n))

  fun number(): U64 =>
    var sum: U64 = 0
    for leaf in _leaves.values() do sum = sum + leaf.n end
    sum

class GS03Leaf
  let n: U64
  new create(n': U64) => n = n'

class GS03Draft is GS03Item
  var _n: U64
  new trn create(n: U64) => _n = n
  fun ref add(n: U64) => _n = _n + n
  fun number(): U64 => _n

interface GS03Producer[A: GS03Item #any*]
  fun ref next_gs03(): (A | None)

class GS03Trees is GS03Producer[GS03Tree iso^]
  var _left: U64 = 3
  fun ref next_gs03(): (GS03Tree iso^ | None) =>
    if _left == 0 then None else GS03Tree(_left = _left - 1) end

class GS03Drafts is GS03Producer[GS03Draft trn^]
  var _left: U64 = 3
  fun ref next_gs03(): (GS03Draft trn^ | None) =>
    if _left == 0 then None else GS03Draft(_left = _left - 1) end

class GS03Shared is GS03Producer[GS03Tree val]
  let _tree: GS03Tree val = GS03Tree(5)
  var _left: U64 = 2
  fun ref next_gs03(): (GS03Tree val | None) =>
    if (_left = _left - 1) == 0 then None else _tree end

primitive GS03Collect
  fun apply[A: GS03Item #any*](from: GS03Producer[A]): Array[A!] =>
    let all = Array[A!]
    while true do
      match from.next_gs03()
      | let item: A! => all.push(consume item)
      | None => break
      end
    end
    all

type GS03Moved[A: GS03Item #any*] is A^

class GS03Slot[A: GS03Item #any*]
  var _item: A!
  new create(item: A!) => _item = consume item
  fun ref swap(item: A!): GS03Moved[A!] => _item = consume item

actor GS03Sink[A: GS03Item #send*]
  let _done: {(A!)} val
  var _held: (A! | None) = None

  new create(done: {(A!)} val) => _done = done

  be put(item: A!) =>
    _held = consume item
    wait(20)

  be wait(turns: U32) =>
    Array[U64].init(0xDEAD, 512)
    @pony_triggergc(@pony_ctx())

    if turns > 0 then
      wait(turns - 1)
    else
      match _held = None
      | let item: A! => _deliver(consume item)
      end
    end

  be _deliver(item: A!) =>
    _done(consume item)

primitive GS03Kind
  fun apply[A: GS03Item #any*](): U8 =>
    iftype A <: GS03Item val then 1
    elseif A <: GS03Item #send* then 2
    elseif A <: GS03Item #any* then 3
    else 4
    end

actor GS03Main
  let _runner: _Runner
  let _idx: USize
  var _passed: I32 = 0
  var _pending: USize = 2

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    let trees = GS03Collect[GS03Tree iso^](GS03Trees)
    try
      let tree: GS03Tree iso = trees.pop()?
      tree.grow(100)
      let frozen: GS03Tree val = consume tree
      check(0, (trees.size() == 2) and (frozen.number() == 111))
    end

    let drafts = GS03Collect[GS03Draft trn^](GS03Drafts)
    try
      let draft: GS03Draft trn = drafts.pop()?
      draft.add(100)
      let frozen: GS03Draft val = consume draft
      check(1, (drafts.size() == 2) and (frozen.number() == 101))
    end

    let shared = GS03Collect[GS03Tree val](GS03Shared)
    check(2, shared.size() == 2)

    let slot = GS03Slot[GS03Tree iso^](GS03Tree(1))
    let first: GS03Tree iso = slot.swap(GS03Tree(2))
    first.grow(1000)
    let second: GS03Tree iso = slot.swap(GS03Tree(3))
    check(3, (first.number() == 1011) and (second.number() == 22))

    check(4, (GS03Kind[GS03Tree val]() == 1) and
      (GS03Kind[GS03Tree iso^]() == 2) and
      (GS03Kind[GS03Draft trn^]() == 3))

    let me: GS03Main tag = this
    GS03Sink[GS03Tree iso^]({(tree: GS03Tree iso) => me.got_tree(consume tree)})
      .put(GS03Tree(7))
    GS03Sink[GS03Tree val]({(tree: GS03Tree val) => me.got_shared(tree)})
      .put(GS03Tree(8))

  fun ref check(bit: U32, ok: Bool) =>
    if ok then
      _passed = _passed or (I32(1) << bit)
    end

  fun ref _finish_sink() =>
    _pending = _pending - 1
    if _pending == 0 then
      _runner.done(
        _idx,
        _passed == 127,
        "passed=" + _passed.string() + " expected=127")
    end

  be got_tree(tree: GS03Tree iso) =>
    tree.grow(1000)
    check(5, tree.number() == 1077)
    _finish_sink()

  be got_shared(tree: GS03Tree val) =>
    check(6, tree.number() == 88)
    _finish_sink()

class GS04Item
  let _parts: Array[GS04Part] = Array[GS04Part]
  new iso create(n: U64) => _parts.push(GS04Part(n))
  fun ref add(n: U64) => _parts.push(GS04Part(n))
  fun sum(): U64 =>
    var total: U64 = 0
    for part in _parts.values() do total = total + part.n end
    total

class GS04Part
  let n: U64
  new create(n': U64) => n = n'

actor GS04Sink[A: GS04Item #send*]
  let _done: {(A!)} val
  var _held: (A! | None) = None

  new create(done: {(A!)} val) => _done = done

  be put(item: A!) =>
    _held = consume item
    wait(20)

  be wait(turns: U32) =>
    Array[U64].init(0xDEAD, 512)
    @pony_triggergc(@pony_ctx())

    if turns > 0 then
      wait(turns - 1)
    else
      match _held = None
      | let item: A! => _deliver(consume item)
      end
    end

  be _deliver(item: A!) =>
    _done(consume item)

primitive GS04Take
  fun apply[A: GS04Item #send*](item: A!): GS04Item iso =>
    iftype A <: GS04Item iso^ then consume item else GS04Item(0) end

primitive GS04IsEphemeral
  fun apply[A: GS04Item #any*](): Bool =>
    iftype A <: GS04Item iso^ then true else false end

class GS04Box[A: GS04Item #any*]
  new create() => None
  fun is_ephemeral(): Bool => GS04IsEphemeral[A]()

primitive GS04IsEphemeralPlain
  fun apply[A: GS04Item #any*](): Bool =>
    iftype A <: GS04Item iso^ then true else false end

primitive GS04IsEphemeralInALambda
  fun apply[A: GS04Item #any*](): Bool =>
    {(): Bool => iftype A <: GS04Item iso^ then true else false end}()

class GS04Label[A: GS04Item #any*]

// Do not reorder or deduplicate: keep GS04Item iso before and after
// GS04Item iso^ in GS04Sink and GS04Take so a check fails if ponyc shares
// one reification across both in either order.
actor GS04Main
  let _runner: _Runner
  let _idx: USize
  var _passed: I32 = 0
  var _pending: USize = 3

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    let me: GS04Main tag = this
    GS04Sink[GS04Item iso]({(item: GS04Item tag) => me.got_iso()})
      .put(GS04Item(1))
    GS04Sink[GS04Item iso^]({(item: GS04Item iso) => me.got(consume item)})
      .put(GS04Item(7))
    GS04Sink[GS04Item iso]({(item: GS04Item tag) => me.got_iso()})
      .put(GS04Item(1))

    let mine: GS04Item ref = GS04Item(5)
    let same: GS04Item tag = mine
    GS04Take[GS04Item iso](same).add(100)
    GS04Take[GS04Item iso^](GS04Item(5)).add(100)
    GS04Take[GS04Item iso](same).add(100)
    check(0, mine.sum() == 5)

    check(1, (not GS04IsEphemeral[GS04Item iso]()) and
      GS04IsEphemeral[GS04Item iso^]() and
      (not GS04Box[GS04Item iso].is_ephemeral()) and
        GS04Box[GS04Item iso^].is_ephemeral())

    let label: Any ref = GS04Label[GS04Item iso^]
    let other: Any ref = GS04Label[GS04Item iso]
    check(2, is_label(label) and (not is_label(other)))

    check(4, (not GS04IsEphemeralPlain[GS04Item iso]()) and
      GS04IsEphemeralPlain[GS04Item iso^]())
    check(5, (not GS04IsEphemeralInALambda[GS04Item iso]()) and
      GS04IsEphemeralInALambda[GS04Item iso^]())

  fun is_label(x: Any ref): Bool =>
    match x
    | let _: GS04Label[GS04Item iso^] ref => true
    else false
    end

  fun ref check(bit: U32, ok: Bool) =>
    if ok then
      _passed = _passed or (I32(1) << bit)
    end

  fun ref _finish_sink() =>
    _pending = _pending - 1
    if _pending == 0 then
      _runner.done(
        _idx,
        _passed == 63,
        "passed=" + _passed.string() + " expected=63")
    end

  be got_iso() =>
    _finish_sink()

  be got(item: GS04Item iso) =>
    item.add(100)
    check(3, item.sum() == 107)
    _finish_sink()

class val GS05A
class val GS05Box[T]

type GS05One is (GS05A | GS05Box[GS05One])
type GS05Two is (GS05A | GS05Box[(GS05A | GS05Box[GS05Two])])
type GS05Three is (GS05A |
  GS05Box[(GS05A | GS05Box[(GS05A | GS05Box[GS05Three])])])

class GS05G[T]
  var s: String ref = String

// Do not reorder or remove: keep _early first so ponyc reaches
// GS05G[GS05Three] before GS05G[GS05Two], and keep _one so
// GS05G[GS05One] stays reachable.
actor GS05Main
  var _early: (GS05G[GS05Three] ref | None) = None
  var _held: (GS05G[GS05Two] ref | None)
  let _one: GS05G[GS05One] = GS05G[GS05One]
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    let g: GS05G[GS05Three] ref = GS05G[GS05Three]
    g.s.append("text")
    _held = g
    next(100)

  be next(n: USize) =>
    @pony_triggergc(@pony_ctx())
    let junk = Array[String ref]
    var i: USize = 0
    while i < 1000 do
      junk.push(String.>append("xxxxx"))
      i = i + 1
    end

    var good = false
    match _held
    | let g: GS05G[GS05Three] ref => good = g.s == "text"
    end

    if not good then
      _after_gc(false, n)
    elseif n == 0 then
      _after_gc(true, 0)
    else
      next(n - 1)
    end

  be _after_gc(ok: Bool, n: USize) =>
    _runner.done(_idx, ok, "corrupted at n=" + n.string())

struct GS06S1
  let a: U8 = 1

struct GS06S2
  let b: U8 = 2

struct GS06Box[A: Any val]
  let v: A
  new create(v': A) => v = v'

struct GS06Tagged[A]
  let id: USize
  new val create(id': USize) => id = id'

struct GS06Keyed[A: Any val]
  let v: A
  let id: U64
  new val create(v': A, id': U64) => v = v'; id = id'
  fun eq(that: GS06Keyed[A] box): Bool => id == that.id

class GS06X

class val GS06K
  new val create() => None

type GS06Boxed is
  ( (GS06Box[U64] val, U8)
  | (GS06Box[String] val, U8)
  | (GS06K, GS06Box[U8] val)
  | (U8, (GS06Box[String] val, GS06Box[U64] val))
  | String )

primitive GS06Text
  fun apply(n: U64): String =>
    let digits: String val = n.string()
    recover
      let s = String(40)
      s.append(digits)
      while s.size() < 40 do s.push('.') end
      s
    end

primitive GS06Match
  fun boxed(x: GS06Boxed): String =>
    match \exhaustive\ x
    | (let s: GS06Box[String] val, _) => "string " + s.v
    | (let s: GS06Box[U64] val, let n: U8) => "u64 " + s.v.string() + n.string()
    | (let k: GS06K, let s: GS06Box[U8] val) => "u8 " + s.v.string()
    | (_, (let s: GS06Box[String] val, let n: GS06Box[U64] val)) =>
      "nested " + s.v + n.v.string()
    | let s: String => s
    end

  fun cast(x: GS06Boxed): String =>
    try
      (let b: GS06Box[U64] val, let n: U8) = x as (GS06Box[U64] val, U8)
      b.v.string()
    else
      "error"
    end

  fun alone[A: Any val](b: GS06Box[A] val): String =>
    match b
    | let u: GS06Box[U8] val => "u8 " + u.v.string()
    | let s: GS06Box[String] val => "string " + s.v
    else
      "other"
    end

  fun tuple[A: Any val](b: (GS06Box[A] val, Any val)): String =>
    match b
    | (let u: GS06Box[U8] val, let n: U8) => "u8 " + u.v.string() + n.string()
    | (let u: GS06Box[U8] val, _) => "u8 " + u.v.string()
    else
      "other"
    end

  fun mixed[A: Any val](b: ((GS06Box[A] val, U8) | String)): String =>
    match b
    | (let u: GS06Box[U8] val, let n: U8) => "u8 " + u.v.string() + n.string()
    | let s: String => s
    else
      "other"
    end

  fun pointer[A](p: Pointer[A] tag): String =>
    match p
    | let _: Pointer[U8] tag => "u8"
    | let _: Pointer[String] tag => "string"
    else
      "other"
    end

  fun same_type[A](
    x: ((GS06Tagged[A!] val, USize) | (GS06Tagged[A!] val, String))): String
  =>
    match \exhaustive\ x
    | (let s: GS06Tagged[A!] val, let n: USize) =>
      "number " + s.id.string() + n.string()
    | (let s: GS06Tagged[A!] val, let t: String) => "text " + t
    end

  fun value[A: Any val](x: GS06Keyed[A] val): String =>
    match x
    | GS06Keyed[U8](1, 5) => "u8 5"
    | GS06Keyed[String]("", 6) => "string 6"
    else
      "other"
    end

  fun value_in_tuple[A: Any val](x: ((GS06Keyed[A] val, U8) | (GS06S1 val, U8)))
    : String
  =>
    match x
    | (GS06Keyed[U8](1, 5), _) => "u8 5"
    | (GS06Keyed[String]("", 6), 1) => "string 6"
    | (let s: GS06S1 val, _) => "s1"
    else
      "other"
    end

  fun beside_any(x: (Any val | (GS06S1 val, GS06K))): String =>
    match x
    | (let s: GS06S1 val, let k: GS06K) => "s1 " + s.a.string()
    else
      "other"
    end

struct GS06Mutable
  var text: String
  new create(text': String) => text = text'

struct GS06Other
  var text: String
  new create(text': String) => text = text'

type GS06Held is ((GS06Mutable ref, U64) | (GS06Other ref, U64) | None)

actor GS06Holder
  let _sink: _LineSink
  let _runner: _Runner
  let _idx: USize
  let _expected: String
  let _held: Array[GS06Held] = Array[GS06Held]

  new create(
    sink: _LineSink,
    runner: _Runner,
    idx: USize,
    expected: String)
  =>
    _sink = sink
    _runner = runner
    _idx = idx
    _expected = expected
    var i: U64 = 0
    while i < 500 do
      _held.push(
        if (i % 2) == 0 then
          (GS06Mutable(GS06Text(i)), i)
        else
          (GS06Other(GS06Text(i)), i)
        end)
      i = i + 1
    end
    collect(20)

  be collect(left: USize) =>
    @pony_triggergc(@pony_ctx())
    var n: USize = 0
    while n < 1000 do GS06Text(U64.max_value()); n = n + 1 end

    if left > 0 then
      collect(left - 1)
    else
      var bad: USize = 0
      for h in _held.values() do
        match h
        | (let m: GS06Mutable, let i: U64) =>
          if m.text != GS06Text(i) then bad = bad + 1 end
        | (let o: GS06Other, let i: U64) =>
          if o.text != GS06Text(i) then bad = bad + 1 end
        end
      end
      _sink.print("bad mutable " + bad.string())
      _after_gc()
    end

  be _after_gc() =>
    _sink.finish(_expected, _runner, _idx)

actor GS06Main
  let _sink: _LineSink
  let _runner: _Runner
  let _idx: USize

  new create(env: Env, runner: _Runner, idx: USize) =>
    _sink = _LineSink
    _runner = runner
    _idx = idx
    let s1: GS06S1 val = recover GS06S1 end
    let s2: GS06S2 val = recover GS06S2 end
    let x: ((GS06S1 val, U8) | (GS06S2 val, U8)) =
      if env.args.size() > 0 then (s2, 3) else (s1, 1) end
    match \exhaustive\ x
    | (let s: GS06S1 val, _) => _sink.print("s1 " + s.a.string())
    | (let s: GS06S2 val, _) => _sink.print("s2 " + s.b.string())
    end

    let u64: GS06Box[U64] val = recover GS06Box[U64](4) end
    let u8: GS06Box[U8] val = recover GS06Box[U8](5) end
    let str: GS06Box[String] val = recover GS06Box[String]("five") end

    let all =
      [as GS06Boxed: (u64, 1); (str, 1); (GS06K, u8); (1, (str, u64)); "s"]

    for b in all.values() do
      _sink.print(GS06Match.boxed(b))
      _sink.print("  " + GS06Match.cast(b))
    end

    _sink.print(GS06Match.alone[U8](u8))
    _sink.print(GS06Match.alone[String](str))
    _sink.print(GS06Match.alone[U64](u64))
    _sink.print(GS06Match.tuple[U8]((u8, U8(2))))
    _sink.print(GS06Match.tuple[U8]((u8, "x")))
    _sink.print(GS06Match.tuple[U64]((u64, U8(2))))
    _sink.print(GS06Match.mixed[U8]((u8, 3)))
    _sink.print(GS06Match.mixed[U64]((u64, 3)))
    _sink.print(GS06Match.mixed[U64]("text"))
    _sink.print(GS06Match.pointer[U8]("x".cpointer()))
    _sink.print(GS06Match.pointer[U16](Pointer[U16]))
    _sink.print(GS06Match.same_type[GS06X iso]((GS06Tagged[GS06X tag](7),
      USize(3))))
    _sink.print(GS06Match.same_type[GS06X trn]((GS06Tagged[GS06X box](8), "x")))
    _sink.print(GS06Match.value[U8](GS06Keyed[U8](0, 5)))
    _sink.print(GS06Match.value[U8](GS06Keyed[U8](0, 6)))
    _sink.print(GS06Match.value[String](GS06Keyed[String]("x", 6)))
    _sink.print(GS06Match.value[U64](GS06Keyed[U64](1, 5)))
    _sink.print(GS06Match.value_in_tuple[U8]((GS06Keyed[U8](0, 5), 1)))
    _sink.print(GS06Match.value_in_tuple[String]((GS06Keyed[String]("x", 6),
      1)))
    _sink.print(GS06Match.value_in_tuple[U64]((GS06Keyed[U64](1, 5), 1)))
    _sink.print(GS06Match.value_in_tuple[U8]((s1, 1)))
    _sink.print(GS06Match.beside_any((s1, GS06K)))
    _sink.print(GS06Match.beside_any((s2.b, GS06K)))
    _sink.print(GS06Match.beside_any("x"))

    let kept: Array[GS06Boxed] iso = recover Array[GS06Boxed] end
    var i: U64 = 0
    while i < 500 do
      let v: String val = GS06Text(i)
      kept.push(if (i % 2) == 0 then
        (recover val GS06Box[U64](i) end, 1)
      else
        (recover val GS06Box[String](v) end, 1)
      end)
      i = i + 1
    end
    collect(consume kept, 20)

  be collect(kept: Array[GS06Boxed] val, left: USize) =>
    @pony_triggergc(@pony_ctx())
    var n: USize = 0
    while n < 1000 do GS06Text(U64.max_value()); n = n + 1 end

    if left > 0 then
      collect(kept, left - 1)
    else
      var bad: USize = 0
      var i: U64 = 0
      for b in kept.values() do
        let expected: String =
          if (i % 2) == 0 then
            "u64 " + i.string() + "1"
          else
            "string " + GS06Text(i)
          end
        if GS06Match.boxed(b) != expected then bad = bad + 1 end
        i = i + 1
      end
      _sink.print("bad " + bad.string())
      let exp: String =
        "s2 2\nu64 41\n  4\nstring five\n  error\nu8 5\n  error\n" +
        "nested five4\n  error\ns\n  error\nu8 5\nstring five\nother\n" +
        "u8 52\nu8 5\nother\nu8 53\nother\ntext\nu8\nother\nnumber 73\n" +
        "text x\nu8 5\nother\nstring 6\nother\nu8 5\nstring 6\nother\ns1\n" +
        "s1 1\nother\nother\nbad 0\nbad mutable 0\n"
      _after_gc(exp)
    end

  be _after_gc(exp: String) =>
    GS06Holder(_sink, _runner, _idx, exp)

interface val GS08Next[Q: Any val, R: Any val]
  fun first_gs08[X: Any val](): GS08Next[X, R]
  fun swap_gs08(): GS08Next[R, Q]
  fun name_gs08(): String

interface val GS08Alt[Q: Any val, R: Any val]
  fun first_gs08[X: Any val](): GS08Alt[X, R]
  fun swap_gs08(): GS08Alt[R, Q]
  fun name_gs08(): String

class GS08Box[T]
  let text: String ref = String.>append("the text")

class GS08Other

actor GS08Act[T]
  let _out: OutStream
  let _done: {()} val
  new create(out: OutStream, done: {()} val) =>
    _out = out
    _done = done
  be hello(s: String) =>
    _out.print("hello " + s)
    _done()
  be other(s: String, n: U64) => _out.print("other " + s + n.string())

actor GS08Holder[A: Any val, B: Any val]
  let _sink: _LineSink
  let _runner: _Runner
  let _idx: USize
  let _box: (GS08Box[GS08Next[A, B]] | GS08Other tag)
  var _act_done: Bool = false
  var _next_done: Bool = false

  new create(sink: _LineSink, runner: _Runner, idx: USize) =>
    _sink = sink
    _runner = runner
    _idx = idx
    _box = GS08Box[GS08Alt[A, B]]
    let me: GS08Holder[A, B] tag = this
    let b = GS08Act[GS08Alt[A, B]](_sink, {() => me.act_done()})
    b.other("one", 1)
    let c: GS08Act[GS08Next[A, B]] = b
    c.hello("two")
    next(100)

  be next(n: USize) =>
    @pony_triggergc(@pony_ctx())
    let junk = Array[String ref]
    var i: USize = 0
    while i < 1000 do
      junk.push(String.>append("xxxxxxxx"))
      i = i + 1
    end

    if n > 0 then
      next(n - 1)
    else
      _after_gc()
    end

  be _after_gc() =>
    _next_done = true
    _maybe_finish()

  be act_done() =>
    _act_done = true
    _maybe_finish()

  fun ref _maybe_finish() =>
    if _act_done and _next_done then
      match \exhaustive\ _box
      | let b: GS08Box[GS08Next[A, B]] =>
        _sink.print("box: " + b.text.clone())
      | let o: GS08Other tag => _sink.print("other")
      end
      _sink.finish("other one1\nhello two\nbox: the text\n", _runner, _idx)
    end

actor GS08Main
  new create(runner: _Runner, idx: USize) =>
    GS08Holder[U8, String](_LineSink, runner, idx)

actor GS09Main
  let _runner: _Runner
  let _idx: USize
  var _wrong: Bool = false

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    after()
    after_two()
    inside()
    report()

  be report() =>
    _runner.done(_idx, not _wrong, "wrong=true")

  fun ref check(a: Array[U64] box, value: U64) =>
    try
      if (a(0)? != value) or (a(7)? != value) or (a.size() != 8) then
        _wrong = true
      end
    else
      _wrong = true
    end

  fun id(a: Array[U64]): Array[U64] => a

  fun collect() =>
    @pony_triggergc(@pony_ctx())
    let fill = Array[Array[U64]]
    var i: USize = 0
    while i < 1000 do
      fill.push(Array[U64].init(0, 8))
      i = i + 1
    end

  be after() =>
    let a = (let z = Array[U64].init(43, 8); z)
    collect()
    check(a, 43)

  be after_two() =>
    let b = (let z = Array[U64].init(60, 8); z)
    let c = (let z = Array[U64].init(61, 8); z)
    collect()
    check(b, 60)
    check(c, 61)

  be inside() =>
    let r = id((let z = Array[U64].init(45, 8); collect(); z))
    check(r, 45)

class GS10A
  var n: U64
  new iso create(n': U64) => n = n'

actor GS10Receiver
  let _out: OutStream
  let _main: GS10Main

  new create(out: OutStream, main: GS10Main) =>
    _out = out
    _main = main

  be take(v: (GS10A val | String val)) =>
    @pony_triggergc(@pony_ctx())
    match v
    | let a: GS10A val => _out.print("val " + a.n.string())
    | let s: String val => _out.print("string " + s)
    end
    _after_gc()

  be _after_gc() =>
    _main.recv_done()

primitive GS10Sender
  fun send[T: GS10A iso](r: GS10Receiver, x: T) =>
    r.take(consume val x)

actor GS10Main
  let _sink: _LineSink
  let _runner: _Runner
  let _idx: USize
  var _self_gc_done: Bool = false
  var _recv_done: Bool = false

  new create(runner: _Runner, idx: USize) =>
    _sink = _LineSink
    _runner = runner
    _idx = idx
    let r = GS10Receiver(_sink, this)
    GS10Sender.send[GS10A iso](r, GS10A(9))
    @pony_triggergc(@pony_ctx())
    _after_self_gc()

  be _after_self_gc() =>
    _self_gc_done = true
    _maybe_finish()

  be recv_done() =>
    _recv_done = true
    _maybe_finish()

  fun ref _maybe_finish() =>
    if _self_gc_done and _recv_done then
      _sink.finish("val 9\n", _runner, _idx)
    end

class val GS11C
  let n: U64

  new val create(n': U64) =>
    n = n'

type GS11OrBox[A: Any #read] is (A | U64 box)
type GS11Tuples is Array[(GS11OrBox[U64], GS11C,
  (None | (GS11OrBox[U64], GS11C)))]

primitive GS11Fill
  fun apply(): GS11Tuples iso^ =>
    recover
      let tuples = GS11Tuples
      var n: U64 = 0
      while n < 2000 do
        tuples.push((n, GS11C(n),
          if (n % 2) == 0 then (n, GS11C(n)) else None end))
        n = n + 1
      end
      tuples
    end

primitive GS11Good
  fun apply(tuples: GS11Tuples box): Bool =>
    var good: U64 = 0
    for (n, c, rest) in tuples.values() do
      let rest_good =
        match rest
        | (let m: U64 box, let d: GS11C) => (m == good) and (d.n == good)
        | None => (good % 2) == 1
        end
      if (n == good) and (c.n == good) and rest_good then good = good + 1 end
    end
    good == 2000

actor GS11Receiver
  let _main: GS11Main
  let _tuples: GS11Tuples val

  new create(main: GS11Main, tuples: GS11Tuples val) =>
    _main = main
    _tuples = tuples
    churn(20)

  be churn(rounds: USize) =>
    let more = Array[GS11C]
    while more.size() < 5000 do more.push(GS11C(999_999)) end
    @pony_triggergc(@pony_ctx())
    if rounds > 0 then
      churn(rounds - 1)
    else
      _check()
    end

  be _check() =>
    _main.received(GS11Good(_tuples))

actor GS11Main
  let _runner: _Runner
  let _idx: USize
  let _tuples: GS11Tuples = GS11Fill()
  var _own_done: Bool = false
  var _received_done: Bool = false
  var _own_good: Bool = false
  var _received_good: Bool = false

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    GS11Receiver(this, GS11Fill())
    churn(20)

  be churn(rounds: USize) =>
    let more = Array[GS11C]
    while more.size() < 5000 do more.push(GS11C(999_999)) end
    @pony_triggergc(@pony_ctx())
    if rounds > 0 then
      churn(rounds - 1)
    else
      _check()
    end

  be _check() =>
    _own_good = GS11Good(_tuples)
    _own_done = true
    _done()

  be received(good: Bool) =>
    _received_good = good
    _received_done = true
    _done()

  fun ref _done() =>
    if _own_done and _received_done then
      _runner.done(
        _idx,
        _own_good and _received_good,
        "own=" + _own_good.string() + " recv=" + _received_good.string())
    end

interface val GS12I1
  fun f_gs12(): String
interface val GS12I2
  fun f_gs12(): String
  fun g_gs12(): String

primitive GS12Text
  fun apply(what: String, n: USize): String =>
    recover String.>append(what).>append(n.string()) end

class val GS12One is GS12I1
  let s: String
  new val create(n: USize) => s = GS12Text("one ", n)
  fun f_gs12(): String => s
class val GS12Two is GS12I2
  let s: String
  new val create(n: USize) => s = GS12Text("two ", n)
  fun f_gs12(): String => s
  fun g_gs12(): String => s

class GS12Box
  var s: String ref
  new create(n: USize) => s = String.>append("box ").>append(n.string())

type GS12T is ((GS12I2, USize) | (GS12I1, USize))
type GS12R is ((GS12Box ref, USize) | (GS12Box val, USize))
type GS12G[A: Any #any, B: Any #any] is ((A, USize) | (B, USize))

actor GS12Garbage
  be make(n: USize) =>
    var i: USize = 0
    while i < n do
      let x = String.>append("garbage garbage ").>append(i.string())
      if x.size() == 0 then @pony_triggergc(@pony_ctx()) end
      i = i + 1
    end
    @pony_triggergc(@pony_ctx())

  be sync(main: GS12Main) =>
    main.garbage_done()

actor GS12Holder
  let _main: GS12Main
  let _a: Array[GS12T] = _a.create()
  let _b: Array[(GS12I1, USize)]
  let _r: Array[GS12R] = _r.create()
  let _f: GS12G[GS12I2, GS12I1]
  new create(main: GS12Main) =>
    _main = main
    _b = _a
    _f = (GS12Two(1000), 1000)
    var i: USize = 0
    while i < 200 do
      _r.push(
        if (i % 2) == 0 then (GS12Box(i), i) else (recover val GS12Box(i) end,
          i) end)
      i = i + 1
    end
  be take(t: GS12T) => _a.push(t); @pony_triggergc(@pony_ctx())
  be take_all(ts: Array[GS12T] val) =>
    for t in ts.values() do _b.push(t) end
    @pony_triggergc(@pony_ctx())
  be take_plain(t: (GS12I1, USize)) => _b.push(t)
  be check(round: USize) =>
    var i: USize = 0
    let junk = Array[String]
    while i < 2000 do
      junk.push(GS12Text("junk ", i))
      i = i + 1
    end
    @pony_triggergc(@pony_ctx())
    var bad: USize = 0
    for t in _a.values() do
      (let i', let n) =
        match t
        | (let x: GS12I1, let n': USize) => (x.f_gs12(), n')
        end
      if (i' != GS12Text("one ", n)) and (i' != GS12Text("two ", n)) then
        bad = bad + 1
      end
    end
    for t in _r.values() do
      match t
      | (let b: GS12Box box, let n: USize) =>
        if b.s != ("box " + n.string()) then bad = bad + 1 end
      end
    end
    match _f
    | (let x: GS12I1, let n: USize) =>
      if x.f_gs12() != "two 1000" then bad = bad + 1 end
    end
    if round == 701 then
      _report_final(round, _a.size(), bad)
    else
      _main.result(round, _a.size(), bad)
    end

  be _report_final(round: USize, size: USize, bad: USize) =>
    _main.result(round, size, bad)

actor GS12Main
  let _sink: _LineSink
  let _runner: _Runner
  let _idx: USize
  var _ok: USize = 0
  var _holder_done: Bool = false
  var _garbage_done: Bool = false
  new create(runner: _Runner, idx: USize) =>
    _sink = _LineSink
    _runner = runner
    _idx = idx
    let h = GS12Holder(this)
    let g = GS12Garbage
    var i: USize = 0
    while i < 300 do
      h.take(if (i % 3) == 0 then (GS12One(i), i) else (GS12Two(i), i) end)
      if (i % 50) == 0 then g.make(1000); h.check(i) end
      i = i + 1
    end
    let ts: Array[GS12T] iso = recover Array[GS12T] end
    while i < 600 do
      ts.push(if (i % 3) == 0 then (GS12One(i), i) else (GS12Two(i), i) end)
      i = i + 1
    end
    h.take_all(consume ts)
    @pony_triggergc(@pony_ctx())
    while i < 700 do h.take_plain((GS12One(i), i)); i = i + 1 end
    g.make(10000)
    g.sync(this)
    h.check(i)
    h.check(i + 1)
  be result(round: USize, size: USize, bad: USize) =>
    if bad > 0 then
      _sink.print("BAD round " + round.string() + " " + bad.string())
    else
      _ok = _ok + 1
    end

    if round == 701 then
      _sink.print("ok " + _ok.string() + " size " + size.string())
      _holder_done = true
      _maybe_finish()
    end

  be garbage_done() =>
    _garbage_done = true
    _maybe_finish()

  fun ref _maybe_finish() =>
    if _holder_done and _garbage_done then
      _sink.finish("ok 8 size 700\n", _runner, _idx)
    end

struct GS13S
  var x: U64
  var s: String

  new create(x': U64) =>
    x = x'
    s = recover String.>append("struct ").>append(x'.string()) end

type GS13Mixed is ((GS13S ref, U8) | (GS13S val, U8))
type GS13Tagged is ((GS13S val, U8) | (GS13S tag, U8))

actor GS13Main
  let _sink: _LineSink
  let _runner: _Runner
  let _idx: USize
  let _a: Array[GS13Mixed] = _a.create()
  let _t: Array[GS13Tagged] = _t.create()

  new create(runner: _Runner, idx: USize) =>
    _sink = _LineSink
    _runner = runner
    _idx = idx
    var i: U64 = 0
    while i < 300 do
      if (i % 2) == 0 then
        _a.push((GS13S(i), 1))
      else
        _a.push((recover val GS13S(i) end, 2))
      end
      _t.push((recover val GS13S(i) end, 3))
      i = i + 1
    end
    @pony_triggergc(@pony_ctx())
    again(0)

  be again(n: USize) =>
    let junk = Array[String]
    var i: USize = 0
    while i < 3000 do
      junk.push(recover String.>append("junk").>append(i.string()) end)
      i = i + 1
    end
    @pony_triggergc(@pony_ctx())
    if n < 5 then again(n + 1) else check() end

  fun check() =>
    var i: U64 = 0
    var bad: USize = 0
    for t in _a.values() do
      match t
      | (let s: GS13S box, let k: U8) =>
        if (s.x != i) or (s.s != ("struct " + i.string())) then
          bad = bad + 1
        end
        if k != (if (i % 2) == 0 then 1 else 2 end) then bad = bad + 1 end
      end
      i = i + 1
    end
    _sink.print(bad.string() + " " + _t.size().string())
    _after_gc()

  be _after_gc() =>
    _sink.finish("0 300\n", _runner, _idx)
