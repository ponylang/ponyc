// An `iftype` whose value goes directly to a declared type has the value of the
// branch that runs, when the branches are different struct types and when they
// are constructor calls.

class Counter
  let n: U8

  new create(n': U8) => n = n'

class Taker[A: Any #read]
  new create() => None

  fun pointer(p: Pointer[A] tag): USize => p.usize()

  fun counter(c: Counter val): U8 => c.n

class Places[A: Any #read]
  let _p: Pointer[U8] tag
  let _q: Pointer[A] tag
  var _field: Pointer[A] tag

  new create(p: Pointer[U8] tag, q: Pointer[A] tag) =>
    _p = p
    _q = q
    _field = q

  fun local(): USize =>
    let x: Pointer[A] tag = iftype A <: U8 then _p else _q end
    x.usize()

  fun ref field(): USize =>
    _field = iftype A <: U8 then _p else _q end
    _field.usize()

  fun argument(): USize =>
    Taker[A].pointer(iftype A <: U8 then _p else _q end)

  fun partial_application(): USize =>
    Taker[A]~pointer(iftype A <: U8 then _p else _q end)()

  fun result(): Pointer[A] tag =>
    iftype A <: U8 then _p else _q end

  fun early_return(early: Bool): Pointer[A] tag =>
    if early then return iftype A <: U8 then _p else _q end end
    _field

  fun all_are(address: USize): Bool =>
    (local() == address) and (argument() == address) and
      (partial_application() == address) and (result().usize() == address) and
      (early_return(true).usize() == address)

  fun constructors(): String =>
    let x: Counter val = iftype A <: U8 then Counter(1) else Counter(2) end
    x.n.string() +
      Taker[A].counter(iftype A <: U8 then Counter(3) else Counter(4) end)
        .string() +
      default().string()

  fun default(
    c: Counter val = iftype A <: U8 then Counter(5) else Counter(6) end)
    : U8
  =>
    c.n

actor Main
  new create(env: Env) =>
    let bytes: Array[U8] val = [1; 2; 3]
    let more: Array[U8] val = [4; 5; 6]
    let words: Array[U16] val = [7; 8; 9]
    let p = bytes.cpointer()
    let m = more.cpointer()
    let w = words.cpointer()

    env.out.print("distinct " +
      ((p.usize() != m.usize()) and (p.usize() != w.usize())).string())

    let taken = Places[U8](p, m)
    env.out.print("then " + taken.all_are(p.usize()).string())
    env.out.print("then field " + (taken.field() == p.usize()).string())
    env.out.print("then constructors " + taken.constructors())

    let other = Places[U16](p, w)
    env.out.print("else " + other.all_are(w.usize()).string())
    env.out.print("else field " + (other.field() == w.usize()).string())
    env.out.print("else constructors " + other.constructors())

    let box_val: UnionBox val = recover val UnionBox(7) end
    env.out.print("union box str " +
      UnionCaller[String].boxed(UnionP1[String], "ok").string() + " " +
      UnionCaller[String].boxed(UnionP2[String], "ok").string())
    env.out.print("union box u8 " +
      UnionCaller[U8].boxed(UnionP1[U8], 5).string() + " " +
      UnionCaller[U8].boxed(UnionP2[U8], 5).string())
    env.out.print("union digest " +
      UnionCaller[U8].digest_and_is(UnionP1[U8], box_val, 5))
    env.out.print("union bare " +
      UnionCaller[String].bare_call(
        UnionBareP1[String], "ok", recover iso UnionBox(7) end).string() +
      " " +
      UnionCaller[U8].bare_call(
        UnionBareP3[U8], 5, recover iso UnionBox(7) end).string())

    UncombinedTests(env.out)

    let sink_u8 = UnionActor[U8](env.out, None)
    let sink = UnionActor[String](env.out, sink_u8)
    UnionCaller[String].inline_send(sink, "hi")

// Distinct nominal types for direct union calls with un-retyped flagged
// iftypes (boxing/match, digestof/is, bare union-of-intersection narrowing,
// and inline actor union sends).

class UnionBox
  var n: U8

  new create(n': U8) => n = n'

  fun ping(): U8 => n

  fun ref pong(): U8 =>
    n = n + 2
    n

class val UnionAlt
  new val create() => None

interface val UnionHasU64
  fun u64(): U64

interface val UnionHasNot
  fun op_not(): Bool

interface val UnionH1
  fun ping(): U8

interface iso UnionH2
  fun ref pong(): U8

interface val UnionI1[A: Any val]
  fun take(x: ((A, UnionBox val) | None)): U8

  fun take_u(x: (UnionHasU64 val | (A, UnionBox val))): Bool

  fun take_b(x: (UnionHasNot val | (A, UnionBox val))): Bool

interface val UnionI2[A: Any val]
  fun take(x: (A, UnionBox ref)): U8

  fun take_u(x: (UnionHasU64 val | (A, UnionBox ref))): Bool

  fun take_b(x: (UnionHasNot val | (A, UnionBox ref))): Bool

primitive UnionP1[A: Any val] is UnionI1[A]
  fun take(x: ((A, UnionBox val) | None)): U8 =>
    match x
    | (_, let b: UnionBox val) => b.n
    else
      0
    end

  fun take_u(x: (UnionHasU64 val | (A, UnionBox val))): Bool =>
    match x
    | let u: UnionHasU64 val => u.u64() != 0
    else
      false
    end

  fun take_b(x: (UnionHasNot val | (A, UnionBox val))): Bool =>
    match x
    | let b: UnionHasNot val => not b.op_not()
    else
      false
    end

primitive UnionP2[A: Any val] is UnionI2[A]
  fun take(x: (A, UnionBox ref)): U8 =>
    x._2.n = x._2.n + 2
    x._2.n

  fun take_u(x: (UnionHasU64 val | (A, UnionBox ref))): Bool =>
    match x
    | let u: UnionHasU64 val => u.u64() != 0
    else
      false
    end

  fun take_b(x: (UnionHasNot val | (A, UnionBox ref))): Bool =>
    match x
    | let b: UnionHasNot val => not b.op_not()
    else
      false
    end

trait val UnionBareI1[A: Any val]
  fun \noalloc\ @take(x: (A, UnionBox val)): U8

trait val UnionBareI2[A: Any val]
  fun \noalloc\ @take(x: ((A, UnionBox val) | None)): U8

trait val UnionBareI3[A: Any val]
  fun \noalloc\ @take(x: (A, UnionBox ref)): U8

trait val UnionBareI4[A: Any val]
  fun \noalloc\ @take(x: ((A, UnionBox ref) | None)): U8

primitive UnionBareP1[A: Any val] is (UnionBareI1[A] & UnionBareI2[A])
  fun \noalloc\ @take(x: ((A, UnionBox val) | None)): U8 =>
    match x
    | (_, let b: UnionBox val) => b.n
    else
      0
    end

primitive UnionBareP3[A: Any val] is (UnionBareI3[A] & UnionBareI4[A])
  fun \noalloc\ @take(x: ((A, UnionBox ref) | None)): U8 =>
    match x
    | (_, let b: UnionBox ref) =>
      b.n = b.n + 2
      b.n
    else
      0
    end

actor UnionActor[A: Any val]
  let _out: OutStream
  let _next: (UnionActor[U8] | None)

  new create(out: OutStream, next: (UnionActor[U8] | None)) =>
    _out = out
    _next = next

  be take(x: ((A, UnionH1 val) | None | UnionAlt val)) =>
    match x
    | (let s: String, let h: UnionH1 val) =>
      _out.print("union send str " + s + " " + h.ping().string())
      match _next
      | let n: UnionActor[U8] =>
        UnionCaller[U8].inline_send(n, 5)
      end
    | (let n: U8, let h: UnionH1 val) =>
      _out.print("union send u8 " + n.string() + " " + h.ping().string())
    end

interface UnionActorI2[A: Any val]
  be take(x: ((A, UnionH2 iso) | None))

primitive UnionCaller[A: Any val]
  fun boxed(r: (UnionI1[A] | UnionI2[A]), a: A): U8 =>
    r.take(iftype A <: String then
      ("hi", recover iso UnionBox(7) end)
    else
      (a, recover iso UnionBox(7) end)
    end)

  fun digest_and_is(
    r: (UnionI1[A] | UnionI2[A]),
    b: UnionBox val,
    a: A)
    : String
  =>
    let d = r.take_u(iftype A <: U8 then
      digestof b
    elseif A <: UnionAlt then
      (UnionAlt, recover iso UnionBox(7) end)
    else
      (a, recover iso UnionBox(7) end)
    end)
    let same = r.take_b(iftype A <: U8 then
      b is b
    elseif A <: UnionAlt then
      (UnionAlt, recover iso UnionBox(7) end)
    else
      (a, recover iso UnionBox(7) end)
    end)
    d.string() + " " + same.string()

  fun \noalloc\ bare_call(
    r: ((UnionBareI1[A] & UnionBareI2[A]) | (UnionBareI3[A] & UnionBareI4[A])),
    a: A,
    b: UnionBox iso)
    : U8
  =>
    r.take(iftype A <: String then
      ("hi", consume b)
    else
      (a, consume b)
    end)

  fun inline_send(r: (UnionActor[A] | UnionActorI2[A]), a: A) =>
    r.take(iftype A <: String then
      ("hi", recover iso UnionBox(7) end)
    else
      (a, recover iso UnionBox(7) end)
    end)
