actor Main
  new create(env: Env) =>
    // zero-parameter constructor as argument and assignment
    Bar.take_foo(Foo)
    Bar.take_foo_val(Foo)
    let qux: Foo iso = Foo

    // sendable-parameter constructor as argument and assignment
    Bar.take_foo(Foo.from_u8(88))
    Bar.take_foo_val(Foo.from_u8(88))
    let bar: Foo iso = Foo.from_u8(88)

    // non-sendable parameter ctor and assignment must fail
    // see RecoverTest.CantAutoRecover_CtorArgWithNonSendableArg
    // and RecoverTest.CantAutoRecover_CtorAssignmentWithNonSendableArg

    //let s: String ref = String
    //Bar.take_foo(Foo.from_str(s)) -> argument not assignable to parameter
    //let baz: Foo iso = Foo.from_str(s) -> right side must be a subtype of left side

    // verify that inheritance hasn't broken
    let x = String
    let y: String ref = x

    if not _check_declared_positions() then
      env.exitcode(1)
    end

  fun _check_declared_positions(): Bool =>
    let r1 = ResultMaker.make_val(11)
    let r2 = ResultMaker.early_return(true, 22)
    let r3 = ResultMaker.early_return(false, 22)
    let r4: ResultVal iso = ResultMaker.make_iso(24)
    let r5: ResultVal trn = ResultMaker.make_trn(25)
    if (r1.n != 11) or (r2.n != 22) or (r3.n != 23) or (r4.n != 24) or
      (r5.n != 25)
    then
      return false
    end

    let d1 = DefaultCaller.take()
    let d2 = DefaultCaller.take_branch()
    if (d1 != 31) or (d2 != 32) then
      return false
    end

    let b1a = BranchCases.from_if(true, 41)
    let b1b = BranchCases.from_if(false, 41)
    let b2a = BranchCases.from_match(true, 42)
    let b2b = BranchCases.from_match(false, 42)
    let b3 = BranchCases.from_try(43)
    let b4a = BranchCases.from_while(true, 44)
    let b4b = BranchCases.from_while(false, 44)
    let b5a = BranchCases.from_repeat(45)
    let b5b = BranchCases.from_repeat(0)
    let b6 = BranchCases.from_with(46)
    if (b1a.n != 41) or (b1b.n != 0) or (b2a.n != 0) or (b2b.n != 42) or
      (b3.n != 43) or (b4a.n != 44) or (b4b.n != 0) or (b5a.n != 45) or
      (b5b.n != 0) or (b6.n != 46)
    then
      return false
    end

    let s_existing: StructVal val = StructVal(70)
    let s1 = StructCases.pick(true, s_existing, 71)
    let s2 = StructCases.pick(false, s_existing, 71)
    if (s1.n != 71) or (s2.n != 70) then
      return false
    end

    let arr1 = [as ArrayVal val: ArrayVal(51); ArrayVal(52)]
    let arr2: Array[ArrayVal val] = [ArrayVal(53)]
    try
      if (arr1(0)?.n != 51) or (arr1(1)?.n != 52) or (arr2(0)?.n != 53) then
        return false
      end
    else
      return false
    end

    let fallback_val: ViewVal val = ViewVal(60)
    let v1 = ViewCases[KeyVal val].branch(fallback_val, 61)
    let v2 = ViewCases[KeyVal val].early(fallback_val, 62)
    let fallback_ref: ViewVal ref = ViewVal(63)
    let v3 = ViewCases[KeyVal ref].branch(fallback_ref, 64)
    let v4 = ViewCases[KeyVal ref].early(fallback_ref, 65)
    (v1.n == 61) and (v2.n == 62) and (v3.n == 63) and (v4.n == 63)

class ResultVal
  let n: U8

  new create(n': U8) =>
    n = n'

primitive ResultMaker
  fun make_val(n: U8): ResultVal val =>
    ResultVal(n)

  fun make_iso(n: U8): ResultVal iso^ =>
    ResultVal(n)

  fun make_trn(n: U8): ResultVal trn^ =>
    ResultVal(n)

  fun early_return(flag: Bool, n: U8): ResultVal val =>
    if flag then return ResultVal(n) end
    ResultVal(n + 1)

class DefaultVal
  let n: U8

  new create(n': U8) =>
    n = n'

primitive DefaultCaller
  fun take(v: DefaultVal val = DefaultVal(31)): U8 =>
    v.n

  fun take_branch(
    v: DefaultVal val = if true then DefaultVal(32) else DefaultVal(0) end)
    : U8
  =>
    v.n

class BranchVal
  let n: U8

  new create(n': U8) =>
    n = n'

  new partial_fail() ? =>
    n = 0
    error

class BranchDisposable
  new ref create() =>
    None

  fun dispose() =>
    None

primitive BranchCases
  fun from_if(flag: Bool, n: U8): BranchVal val =>
    if flag then BranchVal(n) else BranchVal(0) end

  fun from_match(flag: Bool, n: U8): BranchVal val =>
    match flag
    | true => BranchVal(0)
    | false => BranchVal(n)
    end

  fun from_try(n: U8): BranchVal val =>
    try BranchVal.partial_fail()? else BranchVal(n) end

  fun from_while(flag: Bool, n: U8): BranchVal val =>
    while flag do break BranchVal(n) else BranchVal(0) end

  fun from_repeat(n: U8): BranchVal val =>
    repeat
      if n == 0 then continue else break BranchVal(n) end
    until true
    else
      BranchVal(0)
    end

  fun from_with(n: U8): BranchVal val =>
    with d = BranchDisposable do BranchVal(n) end

struct StructVal
  let n: U8

  new create(n': U8) =>
    n = n'

primitive StructCases
  fun pick(flag: Bool, existing: StructVal val, n: U8): StructVal val =>
    if flag then StructVal(n) else existing end

class ArrayVal
  let n: U8

  new create(n': U8) =>
    n = n'

class KeyVal

class ViewVal
  let n: U8

  new create(n': U8) =>
    n = n'

primitive ViewCases[A: KeyVal #read]
  fun branch(fallback: A->ViewVal ref, n: U8): A->ViewVal ref =>
    iftype A <: KeyVal val then ViewVal(n) else fallback end

  fun early(fallback: A->ViewVal ref, n: U8): A->ViewVal ref =>
    iftype A <: KeyVal val then return ViewVal(n) end
    fallback

class Foo
  new create() =>
    None
  new ref from_u8(v: U8) =>
    None
  new ref from_str(s: String ref) =>
    None

primitive Bar
  fun take_foo(foo: Foo iso) =>
    None

  fun take_foo_val(foo: Foo val) =>
    None
