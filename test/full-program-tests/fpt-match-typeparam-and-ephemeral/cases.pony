class MT01C
  var n: U64 = 0

primitive \nosupertype\ MT01Missing

primitive MT01P
  fun f[A: Any #any*](make: {(): (A^ | MT01Missing)} val): A^ ? =>
    make() as A^

primitive MT01Run
  fun apply(out: _SyncOut) =>
    try
      let v: MT01C val = MT01P.f[MT01C iso^](
        {(): (MT01C iso^ | MT01Missing) => recover iso MT01C end })?
      out.push("as-type-arg-ephemeral", "iso " + v.n.string())
    else
      out.push("as-type-arg-ephemeral", "iso err")
    end

    try
      let r: MT01C ref = MT01P.f[MT01C trn^](
        {(): (MT01C trn^ | MT01Missing) => recover trn MT01C end })?
      r.n = 7
      out.push("as-type-arg-ephemeral", "trn " + r.n.string())
    else
      out.push("as-type-arg-ephemeral", "trn err")
    end

    try
      let _: MT01C val = MT01P.f[MT01C iso^](
        {(): (MT01C iso^ | MT01Missing) => MT01Missing })?
      out.push("as-type-arg-ephemeral", "none ok")
    else
      out.push("as-type-arg-ephemeral", "none err")
    end

class MT02Foo
  var n: U64 = 0

class MT02Other

class MT02Box[X]
  var v: X
  new create(v': X) => v = consume v'

primitive MT02Casts
  fun consumed_iso[T: Any iso](x: T): Bool =>
    try
      ((consume x) as MT02Foo iso).n = 1
      true
    else
      false
    end

  fun consumed_union[T: (MT02Foo iso | MT02Other iso | U32)](x: T): U64 =>
    try
      match (consume x) as (MT02Foo iso | U32)
      | let u: U32 => u.u64()
      | let _: MT02Foo tag => 2
      end
    else
      0
    end

  fun consumed_iso_eph[T: Any iso](x: T): U64 =>
    try
      let f: MT02Foo iso = (consume x) as MT02Foo iso^
      f.n = 3
      f.n
    else
      0
    end

  fun unconsumed_iso[T: Any iso](x: T): Bool =>
    try
      (x as MT02Foo iso).n = 4
      true
    else
      false
    end

  fun unconsumed_trn[T: Any trn](x: T): Bool =>
    try
      (x as MT02Foo trn).n = 5
      true
    else
      false
    end

  fun consumed_trn[T: Any trn](x: T): Bool =>
    try
      ((consume x) as MT02Foo trn).n = 6
      true
    else
      false
    end

  fun consumed_trn_eph[T: Any trn](x: T): U64 =>
    try
      let f: MT02Foo trn = (consume x) as MT02Foo trn^
      f.n = 7
      f.n
    else
      0
    end

  fun consumed_tuple_iso[T: Any iso](x: (T, U32)): U64 =>
    try
      (let f: MT02Foo iso, let u: U32) = (consume x) as (MT02Foo iso^, U32)
      f.n = u.u64()
      f.n
    else
      0
    end

  fun consumed_generic_iso[T: Any ref](x: T): Bool =>
    try
      ((consume x) as MT02Box[MT02Foo iso] ref).v.n = 9
      true
    else
      false
    end

primitive MT02Run
  fun apply(out: _SyncOut) =>
    let v: MT02Foo val = MT02Foo
    let bv: MT02Box[MT02Foo val] = MT02Box[MT02Foo val](v)
    let c1_other = MT02Casts.consumed_iso[MT02Other iso](
      recover iso MT02Other end)
    let c1_iso = MT02Casts.consumed_iso[MT02Foo iso](recover iso MT02Foo end)
    let c2_other = MT02Casts.consumed_union[MT02Other iso](
      recover iso MT02Other end)
    let c2_u32 = MT02Casts.consumed_union[U32](42)
    let c2_iso = MT02Casts.consumed_union[MT02Foo iso](recover iso MT02Foo end)
    let c3_other = MT02Casts.consumed_iso_eph[MT02Other iso](
      recover iso MT02Other end)
    let c3_iso = MT02Casts.consumed_iso_eph[MT02Foo iso](recover iso MT02Foo end)
    let c4_other = MT02Casts.unconsumed_iso[MT02Other iso](
      recover iso MT02Other end)
    let c4_iso = MT02Casts.unconsumed_iso[MT02Foo iso](recover iso MT02Foo end)
    let c5_other = MT02Casts.unconsumed_trn[MT02Other trn](
      recover trn MT02Other end)
    let c5_trn = MT02Casts.unconsumed_trn[MT02Foo trn](recover trn MT02Foo end)
    let c6_other = MT02Casts.consumed_trn[MT02Other trn](
      recover trn MT02Other end)
    let c6_trn = MT02Casts.consumed_trn[MT02Foo trn](recover trn MT02Foo end)
    let c7_other = MT02Casts.consumed_trn_eph[MT02Other trn](
      recover trn MT02Other end)
    let c7_trn = MT02Casts.consumed_trn_eph[MT02Foo trn](recover trn MT02Foo end)
    let c8_other = MT02Casts.consumed_tuple_iso[MT02Other iso](
      (recover iso MT02Other end, 8))
    let c8_iso = MT02Casts.consumed_tuple_iso[MT02Foo iso](
      (recover iso MT02Foo end, 8))
    let c9_val = MT02Casts.consumed_generic_iso[MT02Box[MT02Foo val]](bv)
    let c9_iso = MT02Casts.consumed_generic_iso[MT02Box[MT02Foo iso]](
      MT02Box[MT02Foo iso](recover iso MT02Foo end))

    out.push("as-typeparam-to-iso-or-trn",
      "c1: " + c1_other.string() + " " + c1_iso.string())
    out.push("as-typeparam-to-iso-or-trn",
      "c2: " + c2_other.string() + " " + c2_u32.string() + " " +
      c2_iso.string())
    out.push("as-typeparam-to-iso-or-trn",
      "c3: " + c3_other.string() + " " + c3_iso.string())
    out.push("as-typeparam-to-iso-or-trn",
      "c4: " + c4_other.string() + " " + c4_iso.string())
    out.push("as-typeparam-to-iso-or-trn",
      "c5: " + c5_other.string() + " " + c5_trn.string())
    out.push("as-typeparam-to-iso-or-trn",
      "c6: " + c6_other.string() + " " + c6_trn.string())
    out.push("as-typeparam-to-iso-or-trn",
      "c7: " + c7_other.string() + " " + c7_trn.string())
    out.push("as-typeparam-to-iso-or-trn",
      "c8: " + c8_other.string() + " " + c8_iso.string())
    out.push("as-typeparam-to-iso-or-trn",
      "c9: " + c9_val.string() + " " + c9_iso.string())
    out.push("as-typeparam-to-iso-or-trn", "val.n: " + v.n.string())

class MT03X
trait MT03T[A: #any*]
class MT03K[A] is MT03T[A]

primitive MT03P
  fun f[A](x: (MT03T[A] | None)): String =>
    match x
    | let t: MT03T[MT03X iso^] => "T"
    else
      "else"
    end

  fun g[A](x: (MT03T[(A, MT03X iso)] | None)): String =>
    match x
    | let t: MT03T[(A, MT03X iso^)] => "T"
    else
      "else"
    end

primitive MT03Run
  fun apply(out: _SyncOut) =>
    out.push("match-ephemeral-type-arg-beside-type-param", MT03P.f[MT03X ref](MT03K[MT03X ref]))
    out.push("match-ephemeral-type-arg-beside-type-param", MT03P.f[MT03X iso](MT03K[MT03X iso]))
    out.push("match-ephemeral-type-arg-beside-type-param", MT03P.g[U8](MT03K[(U8, MT03X iso)]))

class MT04X

trait MT04T[A: Any #any*]
  fun name(): String

trait MT04HasEph is MT04T[MT04X iso^]

class MT04K is MT04HasEph
  fun name(): String => "K"

class MT04Finder[B: Any #any*]
  fun ref find(x: (MT04HasEph ref | None)): (MT04T[B] ref | None) =>
    match x
    | let t: MT04T[B] ref => t
    end

primitive MT04Run
  fun apply(out: _SyncOut) =>
    match MT04Finder[MT04X iso^].find(MT04K)
    | let t: MT04T[MT04X iso^] ref => out.push("match-ephemeral-type-arg-case-left-out", "found " + t.name())
    else
      out.push("match-ephemeral-type-arg-case-left-out", "not found")
    end

    MT04Finder[MT04X iso].find(None)

class iso MT05C
class MT05G[X: Any #any*]
trait MT05T[X: Any #any*]
trait MT05T2[X: Any #any] is MT05T[X]
class MT05K[X: Any #any*] is MT05T[X]
class MT05Both[X: Any #any] is (MT05T[MT05C iso^] & MT05T2[X])
class MT05D
class MT05Two[X: Any #any*, Y: Any #any]
class MT05H[X: Any #any]
  fun f_mt05(x: (MT05Two[MT05C iso^, MT05D box] | MT05Two[MT05C iso, X])): None => None
interface MT05I[X: Any #any]
  fun f_mt05(x: MT05Two[X, MT05D box]): None

primitive MT05P
  fun class_arg[A: MT05C #send*](x: (MT05G[A] ref | None)): Bool =>
    match x | let y: MT05G[MT05C iso^] ref => true else false end

  fun trait_arg[A: MT05C #send*](x: (MT05K[A] ref | None)): Bool =>
    match x | let y: MT05T[MT05C iso^] ref => true else false end

  fun two_ways[A: Any #any](x: (MT05Both[A] ref | None)): Bool =>
    match x | let y: MT05T[MT05C iso] ref => true else false end

  fun viewed[A: MT05D #read](x: (MT05G[A->MT05C iso^] ref | None)): Bool =>
    match x | let y: MT05G[A->MT05C iso] ref => true else false end

  fun viewed_in_method[A: MT05D #read](x: (MT05H[A->MT05D ref] ref | None)): Bool =>
    match x | let y: MT05I[MT05C iso] ref => true else false end

primitive MT05Run
  fun apply(out: _SyncOut) =>
    if not MT05P.class_arg[MT05C iso^](MT05G[MT05C iso^]) then
      out.exit("match-ephemeral-type-arg-from-type-param", 1); return
    elseif not MT05P.trait_arg[MT05C iso^](MT05K[MT05C iso^]) then
      out.exit("match-ephemeral-type-arg-from-type-param", 2); return
    elseif not MT05P.two_ways[MT05C iso](MT05Both[MT05C iso]) then
      out.exit("match-ephemeral-type-arg-from-type-param", 3); return
    elseif not MT05P.viewed[MT05D val](MT05G[MT05C val]) then
      out.exit("match-ephemeral-type-arg-from-type-param", 4); return
    elseif not MT05P.viewed_in_method[MT05D box](MT05H[MT05D box]) then
      out.exit("match-ephemeral-type-arg-from-type-param", 5); return
    end
    out.push("match-ephemeral-type-arg-from-type-param", "ok")

class MT06X
class MT06Many[A: #any*]
type MT06Rec[A: #any*] is (A | MT06Many[MT06Rec[A]])
trait MT06T[A: #any*]

class MT06K is MT06T[MT06Rec[MT06X iso^]]

primitive MT06P
  fun apply(x: (MT06T[MT06Rec[MT06X iso]] ref | MT06K ref)): String =>
    match x
    | let k: MT06K ref => "K"
    else
      "else"
    end

primitive MT06Run
  fun apply(out: _SyncOut) =>
    out.push("match-ephemeral-type-arg-in-recursive-alias-in-codegen", MT06P(MT06K))

class MT07C

primitive MT07Run
  fun apply(out: _SyncOut) =>
    let u: ((MT07C val | MT07C ref | None), Bool) = (MT07C, true)
    out.push("match-type-arg-capture-after-case-that-takes-every-tuple", MT07P.f[((MT07C val | MT07C ref | None), Bool)]((1, u)))

primitive MT07P
  fun f[A: Any #read](x: (U32, A)): String =>
    match x
    | (let a: U32, let p: ((MT07C tag, Bool box) | (None box, Bool box))) =>
      "first"
    | (let a: U32, (let q: MT07C box, let z: Bool box)) => "second"
    else
      "else"
    end

class MT08C

primitive MT08P
  fun f[A: Any #read](x: (Bool, (A | MT08C ref))): String =>
    match x
    | (true, let t: MT08C box) => "true"
    | (false, let t: MT08C box) => "false"
    | (let b: Bool, let r: MT08C tag) => "tag"
    else
      "else"
    end

primitive MT08Run
  fun apply(out: _SyncOut) =>
    out.push("match-type-arg-capture-after-bool-literals",
      MT08P.f[MT08C box]((false, MT08C)))
    out.push("match-type-arg-capture-after-bool-literals",
      MT08P.f[MT08C box]((true, MT08C)))

interface val MT09Named
  fun name_mt09(): String

class val MT09Bob is MT09Named
  fun name_mt09(): String => "bob"

primitive MT09P
  fun show[A](x: A): String =>
    match \exhaustive\ x
    | let s: String tag => "string"
    | let n: MT09Named tag => "named"
    | let n: None tag => "none"
    | let a: A! => "other"
    end

primitive MT09Run
  fun apply(env: Env, out: _SyncOut) =>
    out.push("match-type-arg-capture-before-type-param-case",
      MT09P.show[String]("s"))
    out.push("match-type-arg-capture-before-type-param-case",
      MT09P.show[(String | None)](None))
    out.push("match-type-arg-capture-before-type-param-case",
      MT09P.show[MT09Bob](MT09Bob))
    out.push("match-type-arg-capture-before-type-param-case",
      MT09P.show[Array[U8] ref](Array[U8]))
    out.push("match-type-arg-capture-before-type-param-case",
      MT09P.show[Stringable](U8(1)))
    out.push("match-type-arg-capture-before-type-param-case",
      MT09P.show[OutStream](env.out))
    out.push("match-type-arg-capture-before-type-param-case",
      MT09P.show[Seq[U8]](Array[U8]))

primitive MT10A0
primitive MT10A1
primitive MT10A2
primitive MT10A3
primitive MT10A4
primitive MT10A5
primitive MT10A6
primitive MT10A7
primitive MT10A8
primitive MT10A9
primitive MT10A10
primitive MT10A11
primitive MT10A12
primitive MT10A13
primitive MT10A14
primitive MT10A15
primitive MT10A16
type MT10As is (MT10A0 | MT10A1 | MT10A2 | MT10A3 | MT10A4 | MT10A5 | MT10A6 | MT10A7 | MT10A8 | MT10A9 | MT10A10 | MT10A11 | MT10A12
  | MT10A13 | MT10A14 | MT10A15 | MT10A16)
type MT10Bs is (MT10A0 | MT10A1 | MT10A2 | MT10A3 | MT10A4 | MT10A5 | MT10A6 | MT10A7 | MT10A8 | MT10A9 | MT10A10 | MT10A11)

class val MT10Failure

primitive MT10P
  fun dead_case[A: Any val, B: Any val, C: Any val](
    x: ((A | None | MT10Failure), B, C)): String
  =>
    match x
    | (let a: A!, let b: B, let c: C) => "a"
    | (None, _, _) => "none"
    | (let f: MT10Failure, _, _) => "failure"
    end

  fun exhaustive[A: Any val, B: Any val](x: (A, B, (U8 | String))): String =>
    match \exhaustive\ x
    | (let a: A, let b: B, let c: U8) => "u8"
    | (let a: A, let b: B, let c: String) => "string"
    end

class MT10Cell[A: Any val, B: Any val]
  let k: (A | None)
  let v: (B | None)

  new create(k': (A | None), v': (B | None)) =>
    k = k'
    v = v'

  fun show(): String =>
    match (k, v)
    | (let a: A, let b: B) => "both"
    | (None, let b: B) => "value"
    | (let a: A, None) => "key"
    | (None, None) => "empty"
    end

primitive MT10Run
  fun apply(out: _SyncOut) =>
    out.push("match-type-arg-capture-with-large-unions",
      MT10P.dead_case[Stringable val, MT10As, MT10As]((None, MT10A1, MT10A2)))
    out.push("match-type-arg-capture-with-large-unions",
      MT10P.dead_case[Stringable val, MT10As, MT10As](
        (MT10Failure, MT10A1, MT10A2)))
    out.push("match-type-arg-capture-with-large-unions",
      MT10P.exhaustive[MT10Bs, MT10Bs]((MT10A1, MT10A2, U8(1))))
    out.push("match-type-arg-capture-with-large-unions",
      MT10P.exhaustive[MT10Bs, MT10Bs]((MT10A1, MT10A2, "s")))
    out.push("match-type-arg-capture-with-large-unions",
      MT10Cell[MT10As, MT10As](MT10A1, None).show())
    out.push("match-type-arg-capture-with-large-unions",
      MT10Cell[MT10As, MT10As](None, None).show())

class MT11C

class MT11G[X: Any #any*]
  var x: X!
  new create(x': X!) => x = consume x'

primitive MT11P
  fun f[A: Any #any](g: MT11G[A] ref): String =>
    match g
    | let h: MT11G[MT11C iso^] ref => "G[C iso^]"
    else
      "else"
    end

primitive MT11Run
  fun apply(out: _SyncOut) =>
    out.push("match-type-arg-denies-ephemeral-type-arg-capture", MT11P.f[MT11C iso](MT11G[MT11C iso](recover MT11C end)))

class MT12C

primitive \nosupertype\ MT12Missing

primitive MT12P
  fun all[A: Any #any*](make: {(): (A^ | MT12Missing)} val): String =>
    match \exhaustive\ make()
    | let c: MT12C tag => "C"
    | let n: MT12Missing => "none"
    | let a: A! => "A"
    end

  fun rest[A: Any #any*](make: {(): (A^ | MT12Missing)} val): String =>
    match make()
    | let c: MT12C tag => "C"
    | let a: A! => "A"
    else
      "else"
    end

primitive MT12Run
  fun apply(out: _SyncOut) =>
    let some = {(): (MT12C iso^ | MT12Missing) => recover iso MT12C end }
    let none = {(): (MT12C iso^ | MT12Missing) => MT12Missing }
    out.push("match-type-arg-ephemeral-in-dead-case", MT12P.all[MT12C iso^](some))
    out.push("match-type-arg-ephemeral-in-dead-case", MT12P.all[MT12C iso^](none))
    out.push("match-type-arg-ephemeral-in-dead-case", MT12P.rest[MT12C iso^](some))
    out.push("match-type-arg-ephemeral-in-dead-case", MT12P.rest[MT12C iso^](none))

class MT13C

primitive \nosupertype\ MT13Missing

class MT13Src[A: Any #any]
  let _make: {(): A^} val
  var _n: USize = 0

  new create(make: {(): A^} val) => _make = make

  fun ref next(): (A^ | MT13Missing) =>
    _n = _n + 1
    if (_n % 2) == 1 then _make() else MT13Missing end

primitive MT13P[A: Any #any]
  fun f(x: MT13Src[A] ref): String =>
    match \exhaustive\ x.next()
    | let n: MT13Missing => "none"
    | let a: A => "some"
    end

  fun g(make: {(): (A^ | MT13Missing)} val): String =>
    match make()
    | let a: A => "some"
    else
      "else"
    end

primitive MT13Run
  fun apply(out: _SyncOut) =>
    let s = MT13Src[MT13C iso]({(): MT13C iso^ => recover iso MT13C end })
    out.push("match-type-arg-ephemeral-without-hat", MT13P[MT13C iso].f(s))
    out.push("match-type-arg-ephemeral-without-hat", MT13P[MT13C iso].f(s))
    let t = MT13Src[MT13C trn]({(): MT13C trn^ => recover trn MT13C end })
    out.push("match-type-arg-ephemeral-without-hat", MT13P[MT13C trn].f(t))
    out.push("match-type-arg-ephemeral-without-hat", MT13P[MT13C trn].f(t))
    out.push("match-type-arg-ephemeral-without-hat",
      MT13P[MT13C iso].g(
        {(): (MT13C iso^ | MT13Missing) => recover iso MT13C end }))

class MT14C

class MT14G[X: #any*]
  new create() => None

trait MT14T[X]

class MT14K[X] is MT14T[X]
  new create() => None

interface MT14J[X]
  fun j_mt14(): (X | None)

class MT14M[X] is MT14J[X]
  new create() => None
  fun j_mt14(): (X | None) => None

type MT14ValHat is String val^

primitive MT14P
  fun hat_in_pattern(x: (MT14G[String val] | None)): String =>
    match x | let y: MT14G[String val^] => "ok" else "no" end

  fun hat_in_operand(x: (MT14G[String val^] | None)): String =>
    match x | let y: MT14G[String val] => "ok" else "no" end

  fun hat_on_ref(x: (MT14G[MT14C ref^] | None)): String =>
    match x | let y: MT14G[MT14C ref] => "ok" else "no" end

  fun hat_on_box(x: (MT14K[MT14C box] | None)): String =>
    match x | let y: MT14T[MT14C box^] => "ok" else "no" end

  fun hat_on_tag(x: (MT14T[MT14C tag^] | None)): String =>
    match x | let y: MT14K[MT14C tag] => "ok" else "no" end

  fun interface_pattern(x: (MT14M[MT14C ref^] | None)): String =>
    match x | let y: MT14J[MT14C ref] => "ok" else "no" end

  fun nested(x: (MT14G[MT14G[MT14ValHat]] | None)): String =>
    match x | let y: MT14G[MT14G[String val]] => "ok" else "no" end

  fun union_pattern(x: (MT14G[MT14C iso] | None)): String =>
    match x | let y: (MT14G[MT14C iso] | MT14G[MT14C iso^]) => "ok" else "no" end

primitive MT14Run
  fun apply(out: _SyncOut) =>
    out.push("match-type-args-with-hat-without-effect", MT14P.hat_in_pattern(MT14G[String val]))
    out.push("match-type-args-with-hat-without-effect", MT14P.hat_in_operand(MT14G[String val^]))
    out.push("match-type-args-with-hat-without-effect", MT14P.hat_on_ref(MT14G[MT14C ref^]))
    out.push("match-type-args-with-hat-without-effect", MT14P.hat_on_box(MT14K[MT14C box]))
    out.push("match-type-args-with-hat-without-effect", MT14P.hat_on_tag(MT14K[MT14C tag^]))
    out.push("match-type-args-with-hat-without-effect", MT14P.interface_pattern(MT14M[MT14C ref^]))
    out.push("match-type-args-with-hat-without-effect", MT14P.nested(MT14G[MT14G[MT14ValHat]]))
    out.push("match-type-args-with-hat-without-effect", MT14P.union_pattern(MT14G[MT14C iso]))

primitive MT15P1
primitive MT15P2
primitive MT15P3

class val MT15Cell[A: Any #share]
  let value: A
  new val create(v: A) => value = v

primitive MT15Check
  fun apply[A: (MT15P1 | MT15P2), B: (MT15P2 | MT15P3)](x: MT15Cell[A]): I32 =>
    match x
    | let _: MT15Cell[B] => 1
    else
      3
    end

primitive MT15Run
  fun apply(out: _SyncOut) =>
    let c: MT15Cell[MT15P1] = MT15Cell[MT15P1](MT15P1)
    out.exit("match-typeparam-in-typearg-constraint-overlap-falls-through", MT15Check[MT15P1, MT15P2](c))

primitive MT16P1
primitive MT16P2
primitive MT16P3

class val MT16Cell[A: Any #share]
  let value: A
  new val create(v: A) => value = v

primitive MT16Check
  fun apply[A: (MT16P1 | MT16P2), B: (MT16P2 | MT16P3)](x: MT16Cell[A]): I32 =>
    match x
    | let _: MT16Cell[B] => 42
    else
      1
    end

primitive MT16Run
  fun apply(out: _SyncOut) =>
    let c: MT16Cell[MT16P2] = MT16Cell[MT16P2](MT16P2)
    out.exit("match-typeparam-in-typearg-constraint-overlap-reifies", MT16Check[MT16P2, MT16P2](c))

class val MT17Wrap[A: Any #share]
  let value: A
  new val create(v: A) => value = v

class val MT17Cell[A: Any #share]
  let value: A
  new val create(v: A) => value = v

primitive MT17Check
  fun apply[A: Any #share, B: Any #share](x: MT17Cell[A]): I32 =>
    match x
    | let _: MT17Cell[MT17Wrap[B] val] => 1
    else
      2
    end

primitive MT17Run
  fun apply(out: _SyncOut) =>
    let c: MT17Cell[U8] = MT17Cell[U8](42)
    out.exit("match-typeparam-in-typearg-falls-through", MT17Check[U8, String](c))

class val MT18Wrap[A: Any #share]
  let value: A
  new val create(v: A) => value = v

interface val MT18I[A: Any #share]
  fun get_value_mt18(): A

class val MT18Cons[A: Any #share] is MT18I[A]
  let _v: A
  new val create(v: A) => _v = v
  fun get_value_mt18(): A => _v

primitive MT18Check
  fun apply[A: Any #share, B: Any #share](x: MT18Cons[A]): I32 =>
    match x
    | let _: MT18I[MT18Wrap[B] val] val => 1
    else
      2
    end

primitive MT18Run
  fun apply(out: _SyncOut) =>
    let c: MT18Cons[U8] = MT18Cons[U8](42)
    out.exit("match-typeparam-in-typearg-interface-falls-through", MT18Check[U8, String](c))

class val MT19Wrap[A: Any #share]
  let value: A
  new val create(v: A) => value = v

interface val MT19I[A: Any #share]
  fun get_value_mt19(): A

class val MT19Cons[A: Any #share] is MT19I[A]
  let _v: A
  new val create(v: A) => _v = v
  fun get_value_mt19(): A => _v

primitive MT19Check
  fun apply[A: Any #share, B: Any #share](x: MT19Cons[A]): I32 =>
    match x
    | let _: MT19I[MT19Wrap[B] val] val => 42
    else
      1
    end

primitive MT19Run
  fun apply(out: _SyncOut) =>
    let inner = MT19Wrap[U32](7)
    let c: MT19Cons[MT19Wrap[U32] val] = MT19Cons[MT19Wrap[U32] val](inner)
    out.exit("match-typeparam-in-typearg-interface-reifies", MT19Check[MT19Wrap[U32] val, U32](c))

class val MT20Wrap[A: Any #share]
  let value: A
  new val create(v: A) => value = v

class val MT20Cell[A: Any #share]
  let value: A
  new val create(v: A) => value = v

primitive MT20Check
  fun apply[A: Any #share](x: MT20Cell[A]): I32 =>
    match x
    | let _: MT20Cell[MT20Wrap[U32] val] => 1
    else
      3
    end

primitive MT20Run
  fun apply(out: _SyncOut) =>
    let c: MT20Cell[U8] = MT20Cell[U8](7)
    out.exit("match-typeparam-in-typearg-pattern-reachable", MT20Check[U8](c))

class val MT21Wrap[A: Any #share]
  let value: A
  new val create(v: A) => value = v

class val MT21Cell[A: Any #share]
  let value: A
  new val create(v: A) => value = v

primitive MT21Check
  fun apply[A: Any #share, B: Any #share](x: MT21Cell[A]): I32 =>
    match x
    | let _: MT21Cell[MT21Wrap[B] val] => 42
    else
      1
    end

primitive MT21Run
  fun apply(out: _SyncOut) =>
    let inner = MT21Wrap[U32](7)
    let c: MT21Cell[MT21Wrap[U32] val] = MT21Cell[MT21Wrap[U32] val](inner)
    out.exit("match-typeparam-in-typearg-reifies", MT21Check[MT21Wrap[U32] val, U32](c))

class val MT22Wrap[A: Any #share]
  let _value: A
  new val create(v: A) => _value = v
  fun value_mt22(): A => _value

interface val MT22I[A: Any #share]
  fun value_mt22(): A

class val MT22Cons[A: Any #share]
  let _v: A
  new val create(v: A) => _v = v
  fun value_mt22(): A => _v

primitive MT22Check
  fun apply[A: Any #share, B: Any #share](x: MT22Cons[A]): I32 =>
    match x
    | let _: MT22I[MT22Wrap[B] val] val => 1
    else
      2
    end

primitive MT22Run
  fun apply(out: _SyncOut) =>
    let c: MT22Cons[U8] = MT22Cons[U8](42)
    out.exit("match-typeparam-in-typearg-structural-interface-falls-through", MT22Check[U8, String](c))

class val MT23Wrap[A: Any #share]
  let _value: A
  new val create(v: A) => _value = v
  fun value_mt23(): A => _value

interface val MT23I[A: Any #share]
  fun value_mt23(): A

class val MT23Cons[A: Any #share]
  let _v: A
  new val create(v: A) => _v = v
  fun value_mt23(): A => _v

primitive MT23Check
  fun apply[A: Any #share, B: Any #share](x: MT23Cons[A]): I32 =>
    match x
    | let _: MT23I[MT23Wrap[B] val] val => 42
    else
      1
    end

primitive MT23Run
  fun apply(out: _SyncOut) =>
    let inner = MT23Wrap[U32](7)
    let c: MT23Cons[MT23Wrap[U32] val] = MT23Cons[MT23Wrap[U32] val](inner)
    out.exit("match-typeparam-in-typearg-structural-interface-reifies", MT23Check[MT23Wrap[U32] val, U32](c))

class val MT24Wrap[A: Any #share]
  let value: A
  new val create(v: A) => value = v

trait val MT24T[A: Any #share]
  fun get_value(): A

class val MT24Cons[A: Any #share] is MT24T[A]
  let _v: A
  new val create(v: A) => _v = v
  fun get_value(): A => _v

primitive MT24Check
  fun apply[A: Any #share, B: Any #share](x: MT24Cons[A]): I32 =>
    match x
    | let _: MT24T[MT24Wrap[B] val] val => 1
    else
      2
    end

primitive MT24Run
  fun apply(out: _SyncOut) =>
    let c: MT24Cons[U8] = MT24Cons[U8](42)
    out.exit("match-typeparam-in-typearg-trait-falls-through", MT24Check[U8, String](c))

class val MT25Wrap[A: Any #share]
  let value: A
  new val create(v: A) => value = v

trait val MT25T[A: Any #share]
  fun get_value(): A

class val MT25Cons[A: Any #share] is MT25T[A]
  let _v: A
  new val create(v: A) => _v = v
  fun get_value(): A => _v

primitive MT25Check
  fun apply[A: Any #share](x: MT25Cons[A]): I32 =>
    match x
    | let _: MT25T[MT25Wrap[U32] val] val => 1
    else
      3
    end

primitive MT25Run
  fun apply(out: _SyncOut) =>
    let c: MT25Cons[U8] = MT25Cons[U8](7)
    out.exit("match-typeparam-in-typearg-trait-pattern-reachable", MT25Check[U8](c))

class val MT26Wrap[A: Any #share]
  let value: A
  new val create(v: A) => value = v

trait val MT26T[A: Any #share]
  fun get_value(): A

class val MT26Cons[A: Any #share] is MT26T[A]
  let _v: A
  new val create(v: A) => _v = v
  fun get_value(): A => _v

primitive MT26Check
  fun apply[A: Any #share, B: Any #share](x: MT26Cons[A]): I32 =>
    match x
    | let _: MT26T[MT26Wrap[B] val] val => 42
    else
      1
    end

primitive MT26Run
  fun apply(out: _SyncOut) =>
    let inner = MT26Wrap[U32](7)
    let c: MT26Cons[MT26Wrap[U32] val] = MT26Cons[MT26Wrap[U32] val](inner)
    out.exit("match-typeparam-in-typearg-trait-reifies", MT26Check[MT26Wrap[U32] val, U32](c))

primitive MT27P

class val MT27Cell[A: Any #share]
  let value: A
  new val create(v: A) => value = v

primitive MT27Check
  fun apply[A: Any #share](x: MT27Cell[(MT27P, A)]): I32 =>
    match x
    | let _: MT27Cell[(MT27P, U8)] => 1
    else
      3
    end

primitive MT27Run
  fun apply(out: _SyncOut) =>
    let c: MT27Cell[(MT27P, String)] = MT27Cell[(MT27P, String)]((MT27P, "hi"))
    out.exit("match-typeparam-in-typearg-tuple-falls-through", MT27Check[String](c))

primitive MT28P

class val MT28Cell[A: Any #share]
  let value: A
  new val create(v: A) => value = v

primitive MT28Check
  fun apply[A: Any #share](x: MT28Cell[(MT28P, A)]): I32 =>
    match x
    | let _: MT28Cell[(MT28P, U8)] => 42
    else
      1
    end

primitive MT28Run
  fun apply(out: _SyncOut) =>
    let c: MT28Cell[(MT28P, U8)] = MT28Cell[(MT28P, U8)]((MT28P, 7))
    out.exit("match-typeparam-in-typearg-tuple-reifies", MT28Check[U8](c))

primitive MT29P

class val MT29Cell[A: Any #share]
  let value: A
  new val create(v: A) => value = v

primitive MT29Check
  fun apply[A: Any #share](x: MT29Cell[(MT29P | A)]): I32 =>
    match x
    | let _: MT29Cell[(MT29P | U8)] => 1
    else
      3
    end

primitive MT29Run
  fun apply(out: _SyncOut) =>
    let c: MT29Cell[(MT29P | String)] = MT29Cell[(MT29P | String)]("hi")
    out.exit("match-typeparam-in-typearg-union-arm-falls-through", MT29Check[String](c))

primitive MT30P

class val MT30Cell[A: Any #share]
  let value: A
  new val create(v: A) => value = v

primitive MT30Check
  fun apply[A: Any #share](x: MT30Cell[(MT30P | A)]): I32 =>
    match x
    | let _: MT30Cell[(MT30P | U8)] => 42
    else
      1
    end

primitive MT30Run
  fun apply(out: _SyncOut) =>
    let c: MT30Cell[(MT30P | U8)] = MT30Cell[(MT30P | U8)](U8(7))
    out.exit("match-typeparam-in-typearg-union-arm-reifies", MT30Check[U8](c))

class MT31X
class MT31Y

trait MT31T[A: #any*]
  fun ref name(): String

class MT31IsY is MT31T[MT31Y iso]
  fun ref name(): String => "IsY"

class MT31B[A: #any*]
type MT31Rec is (None | MT31X iso^ | MT31B[MT31Rec])

class MT31IsRec is MT31T[MT31Rec]
  fun ref name(): String => "IsRec"

interface MT31Plain
  fun f_mt31(): MT31X iso
interface MT31Eph
  fun f_mt31(): MT31X iso^

class MT31IsPlain[A] is MT31T[MT31Plain]
  fun ref name(): String => "IsPlain"
class MT31IsEph is MT31T[MT31Eph]
  fun ref name(): String => "IsEph"

class MT31G[A: #any*]

interface MT31Pair[A, D]
  fun ref get_mt31(): (MT31G[A] | MT31G[D] | None)

class MT31NoPair
  fun ref get_mt31(): None => None

trait MT31Marker
  fun ref mark(): String

trait MT31Nine[A, D, E, F, H, I, J, K, L]
  fun ref nine(): String

class MT31HasNine is (MT31Marker & MT31Nine[MT31X iso, MT31X iso, MT31X iso, MT31X iso, MT31X iso, MT31X iso,
  MT31X iso, MT31X iso, MT31X iso])
  fun ref mark(): String => "marker"
  fun ref nine(): String => "nine"

class MT31NoMarker
  fun ref other() => None

class MT31Lines is Iterator[String iso^]
  fun ref has_next(): Bool => false
  fun ref next(): String iso^ => recover String end

primitive MT31Match
  fun recursive_alias(x: (MT31IsRec tag | MT31IsY)): String =>
    match x
    | let t: MT31T[MT31Y iso] => t.name()
    else
      "not a T[Y iso]"
    end

  fun other_methods(x: (MT31IsPlain[MT31X iso] tag | MT31IsEph)): String =>
    match x
    | let t: MT31T[MT31Eph] => t.name()
    else
      "not a T[Eph]"
    end

  fun type_args_apart(x: (MT31Pair[(MT31X iso, MT31X ref), (MT31X iso, MT31X ref)] | None))
    : String
  =>
    match x
    | let p: MT31Pair[(MT31X iso, MT31X val), (MT31X iso, MT31X val)] => "pair"
    else
      "none"
    end

  fun nine_iso_types(x: (MT31Marker | MT31NoMarker)): String =>
    match x
    | let n: MT31Nine[MT31X iso, MT31X iso, MT31X iso, MT31X iso, MT31X iso, MT31X iso, MT31X iso, MT31X iso,
      MT31X iso] => n.nine()
    else
      "not nine"
    end

  fun type_param[A: Any #any](x: MT31G[A^]): String =>
    match x
    | let g: MT31G[A] => "G"
    else
      "none"
    end

  fun class_beside_its_trait(x: (Iterator[String iso] | MT31Lines | None))
    : String
  =>
    match x
    | let l: MT31Lines => "lines"
    | let i: Iterator[String iso] => "iterator"
    | None => "none"
    end

primitive MT31Run
  fun apply(out: _SyncOut) =>
    out.push("match-types-apart-beside-ephemeral", MT31Match.recursive_alias(MT31IsRec))
    out.push("match-types-apart-beside-ephemeral", MT31Match.recursive_alias(MT31IsY))
    out.push("match-types-apart-beside-ephemeral", MT31Match.other_methods(MT31IsPlain[MT31X iso]))
    out.push("match-types-apart-beside-ephemeral", MT31Match.other_methods(MT31IsEph))
    out.push("match-types-apart-beside-ephemeral", MT31Match.type_args_apart(None))
    out.push("match-types-apart-beside-ephemeral", MT31Match.nine_iso_types(MT31HasNine))
    out.push("match-types-apart-beside-ephemeral", MT31Match.nine_iso_types(MT31NoMarker))
    out.push("match-types-apart-beside-ephemeral", MT31Match.type_param[U8](MT31G[U8]))
    out.push("match-types-apart-beside-ephemeral", MT31Match.class_beside_its_trait(None))
    out.push("match-types-apart-beside-ephemeral", MT31Match.class_beside_its_trait(MT31Lines))

trait val MT32Message[A: #any*]
  fun text(): String

class val MT32Kept is MT32Message[String iso]
  fun text(): String => "kept"

class val MT32Other
  let _text: String
  new val create(text': String) => _text = text'
  fun text(): String => _text

trait MT32Task[A: #any*]
  fun run(): String

class MT32Mover is MT32Task[String iso^]
  fun run(): String =>
    let message: (MT32Message[String iso^] | None) = None
    match message
    | None => "none"
    else
      "some"
    end

class MT32Keeper is MT32Task[String iso]
  fun run(): String => "keeper"

primitive MT32Run
  fun apply(task: MT32Task[String iso]): String => task.run()

primitive MT32Find
  fun apply(x: (MT32Message[String iso] | MT32Other)): String =>
    match x
    | let m: MT32Message[String iso] => m.text()
    | let o: MT32Other => o.text()
    end

primitive MT32Later
  fun apply(out: _SyncOut) =>
    out.push("types-differing-in-ephemerality-in-a-match", MT32Find(MT32Kept))
    out.push("types-differing-in-ephemerality-in-a-match", MT32Find(MT32Other("other")))

// Do not reorder: keep calls in MT32Entry in order so ponyc reaches
// MT32Message[String iso^] before MT32Message[String iso].
primitive MT32Entry
  fun apply(out: _SyncOut) =>
    let mover: MT32Task[String iso^] = MT32Mover
    out.push("types-differing-in-ephemerality-in-a-match", mover.run())
    out.push("types-differing-in-ephemerality-in-a-match", MT32Run(MT32Keeper))
    MT32Later(out)
