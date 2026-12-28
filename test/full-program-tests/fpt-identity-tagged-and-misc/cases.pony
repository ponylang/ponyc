class IT01Counter
  var n: U8 = 0

  fun ref next(): U8 =>
    n = n + 1
    n

primitive IT01Run
  fun apply(env: Env, out: _SyncOut) =>
    let many = env.args.size() > 100
    var ok: U32 = 0

    let a: (Array[U8] val | Array[(U8 | None)] ref) =
      [object val fun f(): U8 => 1 end.f(); {(y: U8): U8 => y + 1 }(1)
        (let x: U8 = 2; x + 1); match U8(4) | let m: U8 => m end]
    match a
    | let v: Array[U8] val =>
      try
        if (v.size() == 4) and (v(0)? == 1) and (v(1)? == 2) and
          (v(2)? == 3) and (v(3)? == 4)
        then
          ok = ok + 1
        end
      end
    end

    let r: (U8 | None) = while true do
      let b: (Array[U8] val | Array[(U8 | None)] ref) =
        [if many then U8(2) else break 1 end]
      break 7
    end
    match r
    | let v: U8 if v == 1 => ok = ok + 2
    end

    let c = IT01Counter
    let d: (Array[U8] ref | Array[(U8 | None)] val) = [c.next(); c.next()]
    if c.n == 2 then ok = ok + 4 end

    out.exit("array-literal-recovered-after-inference", ok.i32())

primitive IT02Run
  fun apply(out: _SyncOut) =>
    let u8s: Array[U8] val = recover val [as U8: 0x89; 0x50; 0x4E; 0x47] end
    let f64s: Array[F64] val = recover val [as F64: 1; 2; 3] end
    let f32s: Array[F32] val = recover val [as F32: 1.5; 2.5] end
    let f64_floats: Array[F64] val = recover val [as F64: 3.14; 2.718] end
    let bools: Array[Bool] val = recover val [as Bool: true; false; true] end
    let u128s: Array[U128] val = recover val [as U128: 0; 1; 42] end
    let single: Array[U32] val = recover val [as U32: 99] end

    try
      if u8s(0)? != 0x89 then out.exit("const-array-literal-values", 1); return end
      if u8s(1)? != 0x50 then out.exit("const-array-literal-values", 1); return end
      if u8s(2)? != 0x4E then out.exit("const-array-literal-values", 1); return end
      if u8s(3)? != 0x47 then out.exit("const-array-literal-values", 1); return end
      if u8s.size() != 4 then out.exit("const-array-literal-values", 1); return end

      if f64s(0)? != 1 then out.exit("const-array-literal-values", 1); return end
      if f64s(1)? != 2 then out.exit("const-array-literal-values", 1); return end
      if f64s(2)? != 3 then out.exit("const-array-literal-values", 1); return end
      if f64s.size() != 3 then out.exit("const-array-literal-values", 1); return end

      if f32s(0)? != 1.5 then out.exit("const-array-literal-values", 1); return end
      if f32s(1)? != 2.5 then out.exit("const-array-literal-values", 1); return end
      if f32s.size() != 2 then out.exit("const-array-literal-values", 1); return end

      if f64_floats(0)? != 3.14 then out.exit("const-array-literal-values", 1); return end
      if f64_floats(1)? != 2.718 then out.exit("const-array-literal-values", 1); return end
      if f64_floats.size() != 2 then out.exit("const-array-literal-values", 1); return end

      if bools(0)? != true then out.exit("const-array-literal-values", 1); return end
      if bools(1)? != false then out.exit("const-array-literal-values", 1); return end
      if bools(2)? != true then out.exit("const-array-literal-values", 1); return end
      if bools.size() != 3 then out.exit("const-array-literal-values", 1); return end

      if u128s(0)? != 0 then out.exit("const-array-literal-values", 1); return end
      if u128s(1)? != 1 then out.exit("const-array-literal-values", 1); return end
      if u128s(2)? != 42 then out.exit("const-array-literal-values", 1); return end
      if u128s.size() != 3 then out.exit("const-array-literal-values", 1); return end

      if single(0)? != 99 then out.exit("const-array-literal-values", 1); return end
      if single.size() != 1 then out.exit("const-array-literal-values", 1); return end
    else
      out.exit("const-array-literal-values", 1); return
    end
    out.push("const-array-literal-values", "ok")

primitive IT03Run
  fun apply(out: _SyncOut) =>
    let a: (Env | None) = None
    let b: (Main | None) = None
    if a is b then
      out.exit("identity-abstract-type-no-subtyping", 1)
    end

class val IT04C

primitive IT04Run
  fun apply(env: Env, out: _SyncOut) =>
    let n = env.args.size().u64()
    if _share_a_tuple(n) and _share_a_number(n) and _share_both(n) then
      out.exit("identity-boxed-tuple-against-boxed-number", 1)
    end

  fun _share_a_tuple(n: U64): Bool =>
    let number: (U64 | (U8, U8)) = n
    let string: (String | (U8, U8)) = "a"
    let c: IT04C = IT04C
    let class_or: (IT04C | U64 | (U8, U8)) = c
    let float: (F64 | (U8, U8)) = n.f64()
    let l: (U64 | (U8, U8)) = (n.u8(), 2)
    let r: (String | (U8, U8)) = (n.u8(), 2)
    let r': (String | (U8, U8)) = (n.u8(), 3)

    let small: (U8 | (U8, U8)) = n.u8()
    let small_tuple: (U8 | (U8, U8)) = (n.u8(), 2)

    if (number is string) or (string is number) then return false end
    if (class_or is string) or (string is class_or) then return false end
    if (number is float) or (float is number) then return false end
    if (number is r) or (r is number) then return false end
    if (l isnt r) or (r isnt l) then return false end
    if (l is r') or (r' is l) then return false end
    if (small is string) or (string is small) then return false end
    if (small is r) or (r is small) then return false end
    if (small is number) or (number is small) then return false end
    if (small_tuple isnt r) or (r isnt small_tuple) then return false end
    true

  fun _share_a_number(n: U64): Bool =>
    let number: (U64 | (U8, U8)) = n
    let tuple: (U64 | (U8, U8)) = (n.u8(), 2)
    let same: (U64 | None) = n
    let other: (U64 | None) = n + 1
    let signed: (U64 | I64) = n.i64()
    let unsigned: (U64 | I64) = n

    if (number isnt same) or (same isnt number) then return false end
    if (number is other) or (other is number) then return false end
    if (tuple is same) or (same is tuple) then return false end
    if (signed is unsigned) or (unsigned is signed) then return false end
    if (signed is same) or (same is signed) then return false end
    if (unsigned isnt same) or (same isnt unsigned) then return false end
    if (unsigned is other) or (other is unsigned) then return false end
    true

  fun _share_both(n: U64): Bool =>
    let number: (U64 | (U8, U8)) = n
    let number': (U64 | (U8, U8)) = n
    let number'': (U64 | (U8, U8)) = n + 1
    let tuple: (U64 | (U8, U8)) = (n.u8(), 2)
    let tuple': (U64 | (U8, U8)) = (n.u8(), 2)
    let tuple'': (U64 | (U8, U8)) = (n.u8(), 3)

    if (number isnt number') or (number is number'') then return false end
    if (tuple isnt tuple') or (tuple is tuple'') then return false end
    if (number is tuple) or (tuple is number) then return false end
    true

primitive IT05Run
  fun apply(out: _SyncOut) =>
    let a: (((U8, U16) | None, U8) | None) = None
    let b: (((U8, U16) | None, U8) | None) = None
    if a is b then
      out.exit("identity-nested-tuple", 1)
    end

primitive IT06Run
  fun apply(out: _SyncOut) =>
    if (U32(0) is U32(0)) and (U32(0) isnt U32(1)) then
      out.exit("identity-numeric-is-numeric", 1)
    end

type IT07MyInt is I64

primitive IT07P
  fun same[A: Any val, B: Any val](a: A, b: B): Bool => a is b
  fun differ[A: Any val, B: Any val](a: A, b: B): Bool => a isnt b

primitive IT07Run
  fun apply(out: _SyncOut) =>
    out.exit("identity-same-width-integers", check())

  fun check(): I32 =>
    if IT07P.same[I64, U64](0, 0) then return 1 end
    if IT07P.same[U64, I64](0, 0) then return 2 end
    if IT07P.same[ISize, I64](0, 0) then return 3 end
    if IT07P.same[USize, U64](0, 0) then return 4 end
    if IT07P.same[I32, U32](1, 1) then return 5 end
    if IT07P.same[I16, U16](1, 1) then return 6 end
    if IT07P.same[I8, U8](1, 1) then return 7 end
    if IT07P.same[I128, U128](1, 1) then return 8 end
    if IT07P.same[ISize, USize](1, 1) then return 9 end
    if IT07P.same[ILong, ULong](1, 1) then return 10 end
    if IT07P.same[ISize, I32](1, 1) then return 11 end
    if IT07P.same[USize, U32](1, 1) then return 17 end
    if IT07P.same[ILong, I64](1, 1) then return 12 end
    if IT07P.same[ILong, I32](1, 1) then return 13 end
    if IT07P.same[IT07MyInt, U64](7, 7) then return 14 end
    if IT07P.same[U64, IT07MyInt](7, 7) then return 15 end
    if not IT07P.differ[I64, U64](0, 0) then return 16 end

    if IT07P.same[(I64, U8), (U64, U8)]((0, 1), (0, 1)) then return 20 end
    if IT07P.same[((I64, Bool), U8), ((U64, Bool), U8)](((0, true), 1),
      ((0, true), 1))
    then
      return 21
    end
    if IT07P.same[(IT07MyInt, U8), (U64, U8)]((7, 1), (7, 1)) then return 22 end
    if not IT07P.differ[(I64, U8), (U64, U8)]((0, 1), (0, 1)) then return 23 end

    let ta: (I64, U8) = (0, 1)
    let tb: (U64, U8) = (0, 1)
    if ta is tb then return 24 end
    if not (ta isnt tb) then return 25 end

    if not IT07P.same[I64, I64](7, 7) then return 30 end
    if IT07P.same[I64, I64](7, 8) then return 31 end
    if IT07P.differ[I64, I64](7, 7) then return 32 end
    if not IT07P.same[ISize, ISize](7, 7) then return 33 end
    if not IT07P.same[ILong, ILong](7, 7) then return 34 end
    if not IT07P.same[Bool, Bool](true, true) then return 35 end
    if not IT07P.same[IT07MyInt, I64](7, 7) then return 36 end
    if not IT07P.same[I64, IT07MyInt](7, 7) then return 37 end
    if not IT07P.same[IT07MyInt, IT07MyInt](7, 7) then return 38 end

    if not IT07P.same[(I64, U8), (I64, U8)]((0, 1), (0, 1)) then return 40 end
    if IT07P.same[(I64, U8), (I64, U8)]((0, 1), (0, 2)) then return 41 end
    if IT07P.same[(I64, U8), (I64, U8)]((0, 1), (3, 1)) then return 42 end
    if not IT07P.same[(IT07MyInt, U8), (I64, U8)]((7, 1), (7, 1)) then return 43 end
    let tc: (I64, U8) = (0, 1)
    if not (ta is tc) then return 44 end

    let u: U32 = 5
    let ub: U32 box = u
    let ut: U32 tag = u
    if not (ub is ut) then return 50 end
    if not (ut is u) then return 51 end

    0

primitive IT08Run
  fun apply(env: Env, out: _SyncOut) =>
    if (env, this, this) isnt (env, this) then
      out.exit("identity-tuple-cardinality", 1)
    end

type _IT09Pair is (U64, U64)
type _IT09Triple is (U64, U64, U64)
type _IT09With[A] is (A, U64)
type _IT09Outer is (_IT09Pair, U8)

class _IT09Holder[A: Any val]
  let _a: A

  new create(a: A) =>
    _a = a

  fun is_pair(p: (U64, U64)): Bool =>
    (_a is p) and (p is _a)

primitive IT09Run
  fun apply(env: Env, out: _SyncOut) =>
    let n = env.args.size().u64()
    let alias: _IT09Pair = (n, 2)
    let generic: _IT09With[U64] = (n, 2)
    let plain: (U64, U64) = (n, 2)
    let other: (U64, U64) = (n, 3)

    if (alias isnt plain) or (plain isnt alias) then return end
    if (generic isnt plain) or (generic isnt alias) then return end
    if not _IT09Holder[_IT09Pair](alias).is_pair(plain) then return end

    if (alias is other) or (other is alias) then return end
    if _IT09Holder[_IT09Pair](alias).is_pair(other) then return end

    let outer_alias: (_IT09Pair, U8) = (alias, 1)
    let outer_plain: ((U64, U64), U8) = (plain, 1)
    let outer_other: ((U64, U64), U8) = (other, 1)

    if (outer_alias isnt outer_plain) or (outer_plain isnt outer_alias) then
      return
    end

    if (outer_alias is outer_other) or (outer_other is outer_alias) then
      return
    end

    let outer: _IT09Outer = (alias, 1)

    if (outer isnt outer_plain) or (outer_plain isnt outer) then return end
    if (outer is outer_other) or (outer_other is outer) then return end

    let triple: _IT09Triple = (n, 2, 3)
    let four: (U64, U64, U64, U64) = (n, 2, 3, 4)

    if (alias is triple) or (triple is alias) then return end
    if (alias is four) or (four is alias) then return end
    if (triple is plain) or (plain is triple) then return end

    let outer_triple: (_IT09Triple, U8) = (triple, 1)

    if (outer_alias is outer_triple) or (outer_triple is outer_alias) then
      return
    end

    out.exit("identity-tuple-type-alias", 1)

class IT10Counter
  let _n: U8
  new create(n: U8 = 1) => _n = n
  fun value(): U8 => _n

primitive IT10Sum
  fun of_both[A: IT10Counter #read](a: A): U8 =>
    a.value() + A.create(10).value()

  fun is_val[A: IT10Counter #any = IT10Counter val](a: A): Bool =>
    iftype A <: IT10Counter val then a.value() == 7 else false end

class IT10Holder
  let _c: IT10Counter ref = IT10Counter(5)

  fun get(): (this->IT10Counter ref | IT10Counter val) => _c

  fun sum(): U8 => IT10Sum.of_both(get())

primitive IT10Caller
  fun is_val[T: (IT10Counter iso | IT10Counter trn)](t: T): Bool =>
    IT10Sum.is_val(consume t)

primitive IT10Run
  fun apply(out: _SyncOut) =>
    let as_ref: (IT10Counter ref | IT10Counter val) = IT10Counter(2)
    let as_val: (IT10Counter ref | IT10Counter val) = recover val IT10Counter(3) end

    var failed: I32 = 0
    if IT10Sum.of_both(as_ref) != 12 then failed = failed + 1 end
    if IT10Sum.of_both(as_val) != 13 then failed = failed + 2 end
    if IT10Holder.sum() != 15 then failed = failed + 4 end
    if not IT10Caller.is_val[IT10Counter iso](recover iso IT10Counter(7) end) then
      failed = failed + 8
    end
    if not IT10Caller.is_val[IT10Counter trn](recover trn IT10Counter(7) end) then
      failed = failed + 16
    end
    if failed == 0 then out.push("infer-concrete-type-argument", "ok") else out.exit("infer-concrete-type-argument", failed) end

primitive IT11Run
  fun apply(out: _SyncOut) =>
    let x: (U8 | U16 | U32) =
      if true then
        U8(1)
      elseif false then
        U16(2)
      else
        U32(3)
      end
    match x
    | let _: U8 => out.exit("literal-branch-union-coerce", 1)
    | let _: U16 => None
    | let _: U32 => None
    end

trait val IT12T
  fun send(p: (String, U8)): String
  fun send_2(s: String, n: U8): String
  fun f(): (String, U8)
  fun f_2(s: String): U8

class val IT12C is IT12T
  fun send(p: (String, U8)): String => "send " + p._1 + " " + p._2.string()
  fun send_2(s: String, n: U8): String => "send_2 " + s + " " + n.string()
  fun f(): (String, U8) => ("f", 1)
  fun f_2(s: String): U8 => 2

class val IT12D is IT12T
  fun send(p: (String, U8)): String => "D"
  fun send_2(s: String, n: U8): String => "D"
  fun f(): (String, U8) => ("D", 0)
  fun f_2(s: String): U8 => 0

primitive IT12Run
  fun apply(out: _SyncOut) =>
    show(out, IT12C)
    show(out, IT12D)

  fun show(out: _SyncOut, t: IT12T) =>
    out.push("method-names-ending-in-a-number", t.send(("a", 1)))
    out.push("method-names-ending-in-a-number", t.send_2("b", 2))
    out.push("method-names-ending-in-a-number", t.f()._1)
    out.push("method-names-ending-in-a-number", t.f_2("x").string())

trait val IT13T
  fun f[A: Any val](x: U8): String
  fun f_U8_val(x: U8): String

class val IT13C is IT13T
  fun f[A: Any val](x: U8): String => "generic " + x.string()
  fun f_U8_val(x: U8): String => "plain " + x.string()

class val IT13D is IT13T
  fun f[A: Any val](x: U8): String => "D"
  fun f_U8_val(x: U8): String => "D"

primitive IT13Run
  fun apply(out: _SyncOut) =>
    show(out, IT13C)
    show(out, IT13D)

  fun show(out: _SyncOut, t: IT13T) =>
    out.push("method-names-generic-and-plain", t.f[U8](1))
    out.push("method-names-generic-and-plain", t.f_U8_val(2))

type IT14MyI is I32
type IT14MyI2 is IT14MyI
type IT14MyU is U8
type IT14MyF is F64

primitive IT14Run
  fun apply(out: _SyncOut) =>
    let a: IT14MyI2 = -7
    out.push("numeric-alias-operators", "div " + (a / 2).string())
    out.push("numeric-alias-operators", "rem " + (a % 3).string())
    out.push("numeric-alias-operators", "lt " + (a < 1).string())
    out.push("numeric-alias-operators", "shr " + (a >> 1).string())
    let u: IT14MyU = 250
    out.push("numeric-alias-operators", "unsigned div " + (u / 3).string())
    out.push("numeric-alias-operators", "unsigned shr " + (u >> 1).string())
    out.push("numeric-alias-operators", "gt " + (u > 3).string())
    let f: IT14MyF = 1.5
    out.push("numeric-alias-operators", "mul " + (f * 2).string())
    var x: IT14MyI = 1
    out.push("numeric-alias-operators", "left first " + (x + (x = 5)).string())

primitive IT15Double
  fun apply[A: (Real[A] val & Number)](a: A): A =>
    iftype A <: F64 then a + a
    elseif A <: U8 then
      let b: U8 = (a * 2) + 0
      b
    else a end

primitive IT15Halves
  fun apply[A: (Integer[A] val & Unsigned)](a: A): (A, A) =>
    iftype A <: U8 then a.divrem(2) else (a, a) end

primitive IT15Smaller
  fun apply[A: Real[A] val](a: A, b: A): A =>
    iftype A <: I32 then
      if (a < b) and (a != b) then -b else a.min(b) end
    else a end

primitive IT15Run
  fun apply(out: _SyncOut) =>
    out.push("operators-of-a-type-parameter-that-is-one-number", IT15Double[F64](1.5).string())
    out.push("operators-of-a-type-parameter-that-is-one-number", IT15Double[U8](4).string())
    out.push("operators-of-a-type-parameter-that-is-one-number", IT15Double[U16](4).string())
    (let half, let rest) = IT15Halves[U8](7)
    out.push("operators-of-a-type-parameter-that-is-one-number", half.string() + " " + rest.string())
    out.push("operators-of-a-type-parameter-that-is-one-number", IT15Smaller[I32](1, 2).string())
    out.push("operators-of-a-type-parameter-that-is-one-number", IT15Smaller[I64](1, 2).string())

class IT16Holder

primitive IT16Expect
  fun val_if[A: Any #read](bit: I32, is_val: Bool): I32 =>
    iftype A <: IT16Holder val then
      if is_val then bit else 0 end
    else
      if is_val then 0 else bit end
    end

trait IT16T
  fun inherited(bit: I32, is_val: Bool): I32 =>
    this.which(bit, is_val)

  fun without_this(bit: I32, is_val: Bool): I32 =>
    which(bit, is_val)

  fun in_literal(bit: I32, is_val: Bool): I32 =>
    let me = this
    object box
      fun apply(): I32 => me.which(bit, is_val)
    end()

  fun which(bit: I32, is_val: Bool): I32

primitive IT16P is IT16T
  fun which(bit: I32, is_val: Bool): I32 =>
    IT16Expect.val_if[this->IT16Holder ref](bit, is_val)

  fun own(bit: I32, is_val: Bool): I32 =>
    this.which(bit, is_val)

class IT16C is IT16T
  fun which(bit: I32, is_val: Bool): I32 =>
    IT16Expect.val_if[this->IT16Holder ref](bit, is_val)

primitive IT16Run
  fun apply(out: _SyncOut) =>
    let p_box: IT16P box = IT16P
    let t_box: IT16T box = IT16P
    let union: (IT16P val | IT16C box) = IT16P
    out.exit("primitive-inherited-method-keeps-this-viewpoint",
      IT16P.inherited(1, true)
        + p_box.inherited(2, false)
        + t_box.inherited(4, false)
        + union.inherited(8, false)
        + p_box.without_this(16, false)
        + t_box.in_literal(32, false)
        + p_box.own(64, true)
        + IT16C.inherited(128, false))

trait IT17T

primitive IT17P is IT17T
  fun on_ref(): I32 => 4
  fun on_iso(): I32 => 4
  fun on_trn(): I32 => 4
  fun partial_application(): I32 => 4
  fun generic[A](): I32 => 4
  fun tag other_tag(): I32 => 4

class IT17C is IT17T

primitive IT17Run
  fun apply(out: _SyncOut) =>
    let t: IT17T ref = IT17C
    let from_match =
      match t
      | let p: IT17P ref =>
        let f = p~partial_application()
        p.on_ref() + f() + p.generic[U8]() + p.other_tag()
      else
        I32(16)
      end
    let from_try =
      try make_iso()?.on_iso() + make_trn()?.on_trn() else I32(32) end
    let from_val = IT17P.other_tag()
    out.exit("primitive-with-mutable-receiver", from_match + from_try + from_val)

  fun tag make_iso(): IT17P iso^ ? => error
  fun tag make_trn(): IT17P trn^ ? => error

class IT18Cell
  var n: I32 = 0
  var other: (IT18Cell | None) = None
  let list: Array[IT18Cell] = Array[IT18Cell]

  new ref create(n': I32) => n = n'

  fun ref link(cell: IT18Cell) => other = cell

  fun total(): I32 =>
    var sum = n
    match other
    | let cell: this->IT18Cell => sum = sum + cell.n
    end
    for cell in list.values() do sum = sum + cell.n end
    sum

primitive IT18Make
  fun element(): IT18Cell iso^ =>
    recover iso
      let pair = (IT18Cell(0), U8(1))
      pair._1.n = 1
      pair._1.link(IT18Cell(2))
      pair._1
    end

  fun field(): IT18Cell iso^ =>
    recover iso
      let cell = IT18Cell(4)
      cell.list.push(IT18Cell(8))
      cell
    end

  fun chain(): IT18Cell iso^ =>
    recover iso
      let cell = IT18Cell(0)
      cell.>link(IT18Cell(16)).n = 32
      cell
    end

primitive IT18Run
  fun apply(out: _SyncOut) =>
    out.exit("recover-values-from-inside",
      IT18Make.element().total() + IT18Make.field().total() + IT18Make.chain().total())

primitive IT19Run
  fun apply(out: _SyncOut) =>
    let div_result: I8 = -128 / -1
    let rem_result: I8 = -128 % -1
    if (div_result == I8.min_value()) and (rem_result == I8(0)) then
      out.exit("regression-2858", 1)
    end

primitive IT20Run
  fun apply(out: _SyncOut) =>
    test[I64]((0, true))
    test[U64]((0, true))
    out.exit("regression-2976", 0)

  fun test[A: Stringable #read](expected: (A, Bool)) =>
    busywork[A](expected._1)

  fun busywork[A: Stringable #read](expected: A) =>
    "." + "." + "." + "." + "." + "." + "." + "." + "." + "." + "." + "." + "."

primitive IT21Run
  fun apply(out: _SyncOut) =>
    let r1 = test_then[U8]()
    let r2 = test_else[None]()

    match (r1, r2)
    | (U8(0), None) => None
    else
      out.exit("regression-3770", 1); return
    end
    out.push("regression-3770", "ok")

  fun test_then[T: U8](): (U8 | None) =>
    iftype T <: U8 then
      0
    end

  fun test_else[T: None](): (U8 | None) =>
    iftype T <: U8 then
      0
    else
      None
    end

primitive IT22Run
  fun apply(out: _SyncOut) =>
    var src: Array[U8] = [1]
    var dest: Array[U8] = [11; 1; 2; 3; 4; 5; 6]
    src.copy_to(dest, 11, 0, 10)
    try
      let v = dest(0)?.i32()
      out.exit("regression-4174", v)
    end

primitive IT23Run
  fun apply(out: _SyncOut) =>
    let z: (I32 | (I32, I32)) = (123, 42)

    match z
    | (123, (let x: I32)) => out.exit("regression-4412", x)
    end

primitive IT24Run
  fun apply(out: _SyncOut) =>
    let div_result: I128 = 0 / -1
    let rem_result: I128 = 0 % -1
    if (div_result == I128(0)) and (rem_result == I128(0)) then
      out.exit("regression-6281", 1)
    end

primitive IT25Run
  fun apply(out: _SyncOut) =>
    var x: U32 = 1

    x = 1
    let r1 = ((x = x + 1; true) and (x > 2))
    if (x != 2) or (r1 != false) then
      out.exit("regression-6422", 1)
      return
    end

    x = 1
    let r2 = ((x = x + 1; false) or (x > 2))
    if (x != 2) or (r2 != false) then
      out.exit("regression-6422", 2)
      return
    end

    x = 1
    let r3 = ((x = x + 1; false) and (x > 2))
    if (x != 2) or (r3 != false) then
      out.exit("regression-6422", 3)
      return
    end

    x = 1
    let r4 = ((x = x + 1; true) or (x > 2))
    if (x != 2) or (r4 != true) then
      out.exit("regression-6422", 4)
      return
    end

    let y: U32 = 1
    let r5 = (((y > 3) or true) and (y > 0))
    if r5 != true then
      out.exit("regression-6422", 5)
      return
    end

    let r6 = (((y > 3) and false) or (y > 0))
    if r6 != true then
      out.exit("regression-6422", 6)
      return
    end

    var n: U32 = 0
    var i: U32 = 0
    while ((n = n + 1; true) and (i < 3)) do i = i + 1 end
    if n != 4 then
      out.exit("regression-6422", 7)
      return
    end

    out.exit("regression-6422", 0)

primitive IT26Run
  fun apply(out: _SyncOut) =>
    let d: I128 = -0x8000_0000_0000_0000_0000_0000_0000_0000 / 0xFFFF_FFFF_FFFF_FFFF
    let r: I128 = -0x8000_0000_0000_0000_0000_0000_0000_0000 % 0xFFFF_FFFF_FFFF_FFFF

    let expected_div: I128 = -9223372036854775808
    let expected_rem: I128 = -9223372036854775808

    if (d == expected_div) and (r == expected_rem) then
      out.exit("regression-6423-div", 1)
    end

primitive IT27Run
  fun apply(out: _SyncOut) =>
    let a: (U32 | String) = U32(42)
    let b: (U32 | String) = U32(42)
    let c: (U32 | String) = U32(99)

    let same_ok = a is b
    let diff_ok = a isnt c

    let d: (I32 | String) = I32(-1)
    let e: (I32 | String) = I32(-1)
    let f: (I32 | String) = I32(0)

    let signed_same_ok = d is e
    let signed_diff_ok = d isnt f

    if same_ok and diff_ok and signed_same_ok and signed_diff_ok then
      out.exit("tagged-ptr-identity-int", 1)
    end

primitive IT28Run
  fun apply(out: _SyncOut) =>
    let s: Stringable = U32(42)
    let result = s.string()

    let s2: Stringable = true
    let result2 = s2.string()

    if (result == "42") and (result2 == "true") then
      out.exit("tagged-ptr-interface-dispatch", 1)
    end

primitive IT29Run
  fun apply(out: _SyncOut) =>
    let a: (U8 | I8 | U32 | Bool | None) = U8(200)
    let b: (U8 | I8 | U32 | Bool | None) = U32(70000)
    let c: (U8 | I8 | U32 | Bool | None) = true
    let d: (U8 | I8 | U32 | Bool | None) = None
    let e: (U8 | I8 | U32 | Bool | None) = I8(-42)

    let a_ok = match a
    | let v: U8 => v == 200
    else false
    end

    let b_ok = match b
    | let v: U32 => v == 70000
    else false
    end

    let c_ok = match c
    | let v: Bool => v == true
    else false
    end

    let d_ok = match d
    | None => true
    else false
    end

    let e_ok = match e
    | let v: I8 => v == -42
    else false
    end

    if a_ok and b_ok and c_ok and d_ok and e_ok then
      out.exit("tagged-ptr-multi-type-match", 1)
    end

primitive IT30Run
  fun apply(out: _SyncOut) =>
    let s1: String val = "hello"
    let s2: String val = recover val "world".clone() end

    let a: (U32 | String) = s1
    let b: (U32 | String) = s1
    let c: (U32 | String) = s2

    let same_ok = a is b
    let diff_ok = a isnt c

    let d: (U32 | String) = U32(42)
    let cross_ok = a isnt d

    if same_ok and diff_ok and cross_ok then
      out.exit("tagged-ptr-nontaggable-identity", 1)
    end

primitive IT31Run
  fun apply(out: _SyncOut) =>
    let u32_box: (U32 | None) = U32.max_value()
    let u32_ok = match u32_box
    | let v: U32 => v == U32.max_value()
    else false
    end

    let i32_box: (I32 | None) = I32(-1)
    let i32_ok = match i32_box
    | let v: I32 => v == -1
    else false
    end

    let u8_box: (U8 | None) = U8(255)
    let u8_ok = match u8_box
    | let v: U8 => v == 255
    else false
    end

    let i8_box: (I8 | None) = I8(-128)
    let i8_ok = match i8_box
    | let v: I8 => v == -128
    else false
    end

    let u16_box: (U16 | None) = U16(65535)
    let u16_ok = match u16_box
    | let v: U16 => v == 65535
    else false
    end

    let i16_box: (I16 | None) = I16(-32768)
    let i16_ok = match i16_box
    | let v: I16 => v == -32768
    else false
    end

    let bool_box: (Bool | None) = true
    let bool_ok = match bool_box
    | let v: Bool => v == true
    else false
    end

    let bool_false_box: (Bool | None) = false
    let bool_false_ok = match bool_false_box
    | let v: Bool => v == false
    else false
    end

    let u32_zero_box: (U32 | None) = U32(0)
    let u32_zero_ok = match u32_zero_box
    | let v: U32 => v == 0
    else false
    end

    let u8_zero_box: (U8 | None) = U8(0)
    let u8_zero_ok = match u8_zero_box
    | let v: U8 => v == 0
    else false
    end

    let i32_zero_box: (I32 | None) = I32(0)
    let i32_zero_ok = match i32_zero_box
    | let v: I32 => v == 0
    else false
    end

    if u32_ok and i32_ok and u8_ok and i8_ok and u16_ok and i16_ok
      and bool_ok and bool_false_ok
      and u32_zero_ok and u8_zero_ok and i32_zero_ok
    then
      out.exit("tagged-ptr-roundtrip-fidelity", 1)
    end

primitive IT32Run
  fun apply(out: _SyncOut) =>
    let t: ((String, U32) | None) = ("hello", U32(42))

    let tuple_ok = match t
    | (let s: String, let n: U32) => (s == "hello") and (n == 42)
    else false
    end

    let t2: ((U32, Bool) | None) = (U32(99), true)

    let tuple2_ok = match t2
    | (let n: U32, let b: Bool) => (n == 99) and b
    else false
    end

    if tuple_ok and tuple2_ok then
      out.exit("tagged-ptr-tuple-element", 1)
    end
