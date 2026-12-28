interface RG01SafeOps[T]
  fun addc(t: T): (T, Bool)
  fun subc(t: T): (T, Bool)

class RG01GenericSum[T: (Int & Integer[T] val & RG01SafeOps[T] val)]
  fun _plus_safe(x: T, y: T): (T, Bool) =>
    x.addc(y)

  fun sum(x: T, y: T): T ? =>
    match _plus_safe(x, y)
    | (let res: T, false) => res
    | (_, true) => error
    end

primitive RG01Run
  fun apply(out: _SyncOut) =>
    try
      out.push("regression-2408", RG01GenericSum[U8].sum(1, 2)?.string())
    end

interface tag _RG02Async
  be write_rg02(data: ByteSeq)

interface ref _RG02Sync
  fun ref sync_rg02()

interface box _RG02Const
  fun const_rg02()

primitive _RG02RefTag[O: (_RG02Sync ref | _RG02Async tag)]
  fun take(o: O) => _take(o)
  fun _take(o: O) => None

primitive _RG02RefShare[O: (_RG02Sync ref | Any #share)]
  fun take(o: O) => _take(o)
  fun _take(o: O) => None

primitive _RG02RefAlias[O: (_RG02Sync ref | Any #alias)]
  fun take(o: O) => _take(o)
  fun _take(o: O) => None

primitive _RG02ValAlias[O: (_RG02Const val | Any #alias)]
  fun take(o: O) => _take(o)
  fun _take(o: O) => None

primitive _RG02BoxTag[O: (_RG02Const box | _RG02Async tag)]
  fun take(o: O) => _take(o)
  fun _take(o: O) => None

primitive _RG02BoxShare[O: (_RG02Const box | Any #share)]
  fun take(o: O) => _take(o)
  fun _take(o: O) => None

primitive _RG02BoxAlias[O: (_RG02Const box | Any #alias)]
  fun take(o: O) => _take(o)
  fun _take(o: O) => None

primitive _RG02TagRef[O: (_RG02Async tag | _RG02Sync ref)]
  fun take(o: O) => _take(o)
  fun _take(o: O) => None

primitive _RG02TagBox[O: (_RG02Async tag | _RG02Const box)]
  fun take(o: O) => _take(o)
  fun _take(o: O) => None

primitive _RG02TagRead[O: (_RG02Async tag | _RG02Const #read)]
  fun take(o: O) => _take(o)
  fun _take(o: O) => None

primitive _RG02TagAlias[O: (_RG02Async tag | Any #alias)]
  fun take(o: O) => _take(o)
  fun _take(o: O) => None

primitive _RG02ReadTag[O: (_RG02Const #read | _RG02Async tag)]
  fun take(o: O) => _take(o)
  fun _take(o: O) => None

primitive _RG02ReadShare[O: (_RG02Const #read | Any #share)]
  fun take(o: O) => _take(o)
  fun _take(o: O) => None

primitive _RG02ReadAlias[O: (_RG02Const #read | Any #alias)]
  fun take(o: O) => _take(o)
  fun _take(o: O) => None

primitive _RG02ShareRef[O: (Any #share | _RG02Sync ref)]
  fun take(o: O) => _take(o)
  fun _take(o: O) => None

primitive _RG02ShareBox[O: (Any #share | _RG02Const box)]
  fun take(o: O) => _take(o)
  fun _take(o: O) => None

primitive _RG02ShareRead[O: (Any #share | _RG02Const #read)]
  fun take(o: O) => _take(o)
  fun _take(o: O) => None

primitive _RG02ShareAlias[O: (Any #share | Any #alias)]
  fun take(o: O) => _take(o)
  fun _take(o: O) => None

primitive _RG02AliasRef[O: (Any #alias | _RG02Sync ref)]
  fun take(o: O) => _take(o)
  fun _take(o: O) => None

primitive _RG02AliasVal[O: (Any #alias | _RG02Const val)]
  fun take(o: O) => _take(o)
  fun _take(o: O) => None

primitive _RG02AliasBox[O: (Any #alias | _RG02Const box)]
  fun take(o: O) => _take(o)
  fun _take(o: O) => None

primitive _RG02AliasTag[O: (Any #alias | _RG02Async tag)]
  fun take(o: O) => _take(o)
  fun _take(o: O) => None

primitive _RG02AliasRead[O: (Any #alias | _RG02Const #read)]
  fun take(o: O) => _take(o)
  fun _take(o: O) => None

primitive _RG02AliasShare[O: (Any #alias | Any #share)]
  fun take(o: O) => _take(o)
  fun _take(o: O) => None

primitive _RG02FoldChain[O: (_RG02Sync ref | _RG02Async tag | _RG02Const box)]
  fun take(o: O) => _take(o)
  fun _take(o: O) => None

primitive _RG02IssueExample[O: (_RG02Async tag | _RG02Sync ref)]
  fun _write(out: O, data: String) =>
    iftype O <: _RG02Async tag then None
    elseif O <: _RG02Sync ref then None
    end

  fun ok(out: O) =>
    _write(out, "ok")

actor _RG02Sink
  be write_rg02(data: ByteSeq) => None

primitive RG02Run
  fun apply(out: _SyncOut) =>
    _RG02IssueExample[_RG02Async].ok(_RG02Sink)
    out.push("regression-2674", "ok")

primitive RG03Foo
  fun apply() : (U32 | None) => 1

type RG03Bar is (U32 | None)

class RG03Runner
  let bar : RG03Bar

  new create(out: _SyncOut) =>
      match \exhaustive\ RG03Foo()
      | let result : U32 =>
          bar = result
      | None =>
          bar = 0
      end
    out.push("regression-3615", "ok")

primitive RG03Run
  fun apply(out: _SyncOut) =>
    RG03Runner(out)

primitive RG04Foo[T: (Unsigned & UnsignedInteger[T])]
  fun boom() =>
    iftype T <: U8 then
      None
    end
  fun baam1[S: (Unsigned & UnsignedInteger[S] & U8)](t: S): U32 =>
    t.u32()
  fun baam2[S: (U8 & Unsigned & UnsignedInteger[S])](t: S): U32 =>
    t.u32()

primitive RG04Run
  fun apply(out: _SyncOut) =>
    RG04Foo[U8].boom()
    out.push("regression-3658", "ok")

class RG05A
  let n: USize
  let m: USize

  new create(n': USize) =>
    n = n'
    m = 0

  new with_m(n': USize, m': USize) =>
    n = n'
    m = m'

primitive RG05Run
  fun apply(out: _SyncOut) =>
    let ctor1 = RG05A~create(1)
    let a1: RG05A = ctor1()

    let ctor2 = RG05A~with_m(2, 3)
    let a2: RG05A = ctor2()

    let ctor3 = RG05A~with_m(4)
    let a3: RG05A = ctor3(5)

    let ctor4 = RG05A~create(6)
    let a4a: RG05A = ctor4()
    let a4b: RG05A = ctor4()

    if (a1.n == 1) and (a2.n == 2) and (a2.m == 3) and
       (a3.n == 4) and (a3.m == 5) and (a4a.n == 6) and (a4b.n == 6) then
      out.push("regression-4783", "ok")
    else
      out.exit("regression-4783", 1)
    end


primitive RG06Shift[A: (Integer[A] & (U8 | U16 | U32))]
  fun apply(): A => 1 << 2
  fun nested(): A => (1 << 2) or 3
  fun boxed(): A => (recover box 2 end) << 1
  fun nested_boxed(): A => 1 + ((recover box 2 end) << 1)

// The type of the `iftype` is a union, but each branch fits in an `A`.
primitive RG06Iftype[A: (Real[A] val & Number)]
  fun apply(): A => 3 + (iftype A <: U8 then 1 else 2 end)
  fun nested(): A => 3 + (3 + (iftype A <: U8 then 1 else 2 end))
  fun chain(): A =>
    3 + (iftype A <: U8 then 1 elseif A <: F64 then 2.5 else 2 end)

// This has the operator of an `I32` too.
primitive RG06Shl
  fun shl(y: U32): I32 => -1

primitive RG06Run
  fun apply(out: _SyncOut) =>
    // The parameter of `I32.shl` is a `U32`, but both literals are `I32`s.
    let shifted: I32 = 1 << 3
    let some = shifted == 8
    let value: F64 = 3 + (recover if some then 2.5 else 7 end end)
    let boxed: F64 = (recover box 2.5 end) + 1.5
    if (shifted == 8) and (RG06Shift[U8]() == 4) and
      (RG06Shift[U32].nested() == 7) and (RG06Shift[U16].boxed() == 4) and
      (RG06Shift[U8].nested_boxed() == 5) and (value == 5.5) and
      (boxed == 4) and (either(true) == 8) and (either(false) == -1) and
      (RG06Iftype[U8]() == 4) and
      (RG06Iftype[I32]() == 5) and (RG06Iftype[U8].nested() == 7) and
      (RG06Iftype[F64].chain() == 5.5)
    then
      out.push("regression-9322", "ok")
    else
      out.exit("regression-9322", 1)
    end

  fun either(some: Bool): I32 =>
    (recover val if some then 1 else RG06Shl end end) << 3
