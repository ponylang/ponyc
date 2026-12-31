class MS01Inner
  let n: U64
  new create(n': U64) => n = n'

class MS01Holder
  fun same[X: Any #any](x: X!, y: Any tag): Bool => x is y

primitive MS01P
  fun by_name[X: Any #any](x: X!): Bool =>
    let t: Any tag = x
    {()(x, t): Bool => x is t}()

  fun typed[X: Any #any](x: X!): Bool =>
    let t: Any tag = x
    {()(y: X! = x, t): Bool => y is t}()

  fun literal[X: Any #any](x: X!): Bool =>
    let t: Any tag = x
    let a = object fun same(): Bool => x is t end
    a.same()

  fun tuple[X: Any #any](x: (X!, U64)): Bool =>
    let t: Any tag = x._1
    {()(x, t): Bool => (x._1 is t) and (x._2 == 7)}()

  fun type_argument[X: Any #any](x: Array[X!] ref, t: Any tag): Bool =>
    {()(x, t): Bool => try x(0)? is t else false end}()

  fun partial[X: Any #any](x: X!): Bool =>
    let t: Any tag = x
    let h: MS01Holder ref = MS01Holder
    (h~same[X](x, t))()

  fun all[X: Any #any](x: X!): Bool =>
    by_name[X](x) and typed[X](x) and literal[X](x) and tuple[X]((x, 7)) and
      type_argument[X]([as X!: x], x) and partial[X](x)

primitive MS01Run
  fun apply(out: _SyncOut) =>
    let case_label = "capture-of-aliased-type-parameter"
    var code: I32 = 0
    let i: MS01Inner iso = recover MS01Inner(1) end
    if MS01P.all[MS01Inner iso](i) then code = code + 1 end
    let t: MS01Inner trn = recover MS01Inner(2) end
    if MS01P.all[MS01Inner trn](t) then code = code + 2 end
    if MS01P.all[MS01Inner ref](MS01Inner(3)) then code = code + 4 end
    if MS01P.all[MS01Inner val](recover MS01Inner(4) end) then
      code = code + 8
    end
    if MS01P.all[MS01Inner box](MS01Inner(5)) then code = code + 16 end
    if MS01P.all[MS01Inner tag](MS01Inner(6)) then code = code + 32 end
    out.exit(case_label, code)

interface val MS02W
  fun area_ms02(width: U32, height: U32): U32

interface val MS02H
  fun area_ms02(height: U32, width: U32): U32

struct MS02S[X: Any val]
  let n: U32
  new create(n': U32) => n = n'

interface MS02EqW
  fun box eq(that: MS02S[MS02W] box): Bool
  fun w_ms02()

interface MS02EqH
  fun box eq(that: MS02S[MS02H] box): Bool
  fun h_ms02()

class MS02Same
  let _n: U32
  new create(n: U32) => _n = n
  fun box eq(that: MS02S[MS02W] box): Bool => _n == that.n
  fun w_ms02() => None
  fun h_ms02() => None

class MS02Next
  let _n: U32
  new create(n: U32) => _n = n
  fun box eq(that: MS02S[MS02H] box): Bool => (_n + 1) == that.n
  fun w_ms02() => None
  fun h_ms02() => None

primitive MS02Run
  fun apply(out: _SyncOut) =>
    let case_label = "eq-of-pattern-with-equivalent-struct-parameters"
    for p in [as (MS02EqW & MS02EqH): MS02Same(5); MS02Same(6); MS02Next(4)
      MS02Next(5)].values() do
      out.push(case_label, by_w(p, MS02S[MS02W](5)) + " " +
        by_h(p, MS02S[MS02H](5)))
    end

  fun by_w(p: (MS02EqW & MS02EqH), x: MS02S[MS02W]): String =>
    match x
    | p => "equal"
    else "different"
    end

  fun by_h(p: (MS02EqH & MS02EqW), x: MS02S[MS02H]): String =>
    match x
    | p => "equal"
    else "different"
    end

class MS03G[A]

class MS03Make[A]
  fun plain(): MS03G[A!] ref => MS03G[A!]
  fun union(): MS03G[(A! | U8)] ref => MS03G[(A! | U8)]
  fun tuple(): MS03G[(A!, U8)] ref => MS03G[(A!, U8)]
  fun nested(): MS03G[MS03G[A!]] ref => MS03G[MS03G[A!]]

primitive MS03Name
  fun apply(a: Any ref): U8 =>
    match a
    | let _: MS03G[String iso] ref => 1
    | let _: MS03G[String iso!] ref => 2
    | let _: MS03G[String trn] ref => 3
    | let _: MS03G[String trn!] ref => 4
    | let _: MS03G[(String iso | U8)] ref => 5
    | let _: MS03G[(String iso! | U8)] ref => 6
    | let _: MS03G[(String iso, U8)] ref => 7
    | let _: MS03G[(String iso!, U8)] ref => 8
    | let _: MS03G[MS03G[String iso]] ref => 9
    | let _: MS03G[MS03G[String iso!]] ref => 10
    else
      0
    end

primitive MS03Method
  fun name[A](): U8 => MS03Name(MS03G[A])
  fun aliased[A](): U8 => name[A!]()

primitive MS03Run
  fun apply(out: _SyncOut) =>
    let case_label = "match-aliased-type-argument"
    var code: I32 = 0

    if
      (MS03Name(MS03G[String iso]) == 1) and
        (MS03Name(MS03G[String iso!]) == 2) and
        (MS03Name(MS03G[String trn]) == 3) and
          (MS03Name(MS03G[String trn!]) == 4)
    then
      code = code or 1
    end

    let iso_make: MS03Make[String iso] ref = MS03Make[String iso]
    if
      (MS03Name(iso_make.plain()) == 2) and
        (MS03Name(MS03Make[String trn].plain()) == 4)
    then
      code = code or 2
    end

    if
      (MS03Name(iso_make.union()) == 6) and
        (MS03Name(iso_make.tuple()) == 8) and
        (MS03Name(iso_make.nested()) == 10)
    then
      code = code or 4
    end

    if
      (MS03Method.name[String iso]() == 1) and
        (MS03Method.aliased[String iso]() == 2) and
        (MS03Method.name[String trn]() == 3) and
        (MS03Method.aliased[String trn]() == 4)
    then
      code = code or 8
    end

    out.exit(case_label, code)

class MS04X

class MS04G[A: #any*]

trait MS04T[A: #any*]

class MS04IsoAlias is MS04T[MS04X iso!]

interface MS04I[A: #any*]
  fun f_ms04(): MS04G[A] ref

class MS04HasF
  fun f_ms04(): MS04G[MS04X iso!] ref => MS04G[MS04X iso!]

class MS04Make[A: #any*]
  fun apply(): MS04G[A!] ref => MS04G[A!]
  fun tuple(): (MS04G[A!] ref, U8) => (MS04G[A!], 1)

primitive MS04Name
  fun apply(a: Any ref): U8 =>
    match a
    | let _: MS04G[MS04X iso] ref => 1
    | let _: MS04G[MS04X iso^] ref => 2
    | let _: MS04G[MS04X tag] ref => 3
    | let _: MS04G[MS04X box] ref => 4
    | let _: MS04G[MS04X trn] ref => 5
    | let _: MS04T[MS04X tag] ref => 7
    | let _: MS04I[MS04X tag] ref => 8
    else
      0
    end

  fun in_tuple(a: (Any ref, U8)): U8 =>
    match a
    | (let _: MS04G[MS04X tag] ref, let _: U8) => 6
    else
      0
    end

  fun swapped(a: Any ref): U8 =>
    match a
    | let _: MS04G[MS04X iso!] ref => 1
    | let _: MS04G[MS04X trn!] ref => 2
    else
      0
    end

primitive MS04Run
  fun apply(out: _SyncOut) =>
    let case_label = "match-aliased-type-argument-as-tag-or-box"
    var code: I32 = 0

    if
      (MS04Name(MS04G[MS04X iso!]) == 3) and
        (MS04Name(MS04G[MS04X tag]) == 3) and
        (MS04Name(MS04G[MS04X trn!]) == 4) and (MS04Name(MS04G[MS04X box]) == 4)
    then
      code = code or 1
    end

    if
      (MS04Name(MS04Make[MS04X iso]()) == 3) and
        (MS04Name(MS04Make[MS04X trn]()) == 4) and
        (MS04Name(MS04Make[MS04X iso^]()) == 1) and
          (MS04Name(MS04Make[MS04X trn^]()) == 5)
    then
      code = code or 2
    end

    if
      (MS04Name.swapped(MS04G[MS04X tag]) == 1) and
        (MS04Name.swapped(MS04G[MS04X box]) == 2) and
        (MS04Name.swapped(MS04G[MS04X iso]) == 0) and
          (MS04Name.swapped(MS04G[MS04X trn]) == 0)
    then
      code = code or 4
    end

    if
      (MS04Name.in_tuple(MS04Make[MS04X iso].tuple()) == 6) and
        (MS04Name(MS04IsoAlias) == 7) and
        (MS04Name(MS04HasF) == 8)
    then
      code = code or 8
    end

    out.exit(case_label, code)

class MS05X

class MS05G[A]

interface MS05MakesAlias
  fun f_ms05(): MS05X iso!

interface MS05MakesTag
  fun f_ms05(): MS05X tag

type MS05OrNone[A] is (A | None)
type MS05RecAlias is (MS05X iso! | None | MS05G[MS05RecAlias])
type MS05RecTag is (MS05X tag | None | MS05G[MS05RecTag])

primitive MS05Matches
  fun tuple(a: Any ref): String =>
    match a | let _: MS05G[(MS05X tag, U8)] => "ok" else "bad" end

  fun union(a: Any ref): String =>
    match a | let _: MS05G[(MS05X tag | None)] => "ok" else "bad" end

  fun one(a: Any ref): String =>
    match a | let _: MS05G[MS05X tag] => "ok" else "bad" end

  fun structural(a: Any ref): String =>
    match a | let _: MS05G[MS05MakesTag] => "ok" else "bad" end

  fun recursive(a: Any ref): String =>
    match a | let _: MS05G[MS05RecTag] => "ok" else "bad" end

  fun lambda(a: Any ref): String =>
    match a | let _: MS05G[{(MS05X tag): MS05X tag} val] => "ok" else "bad" end

  fun intersection(a: Any ref): String =>
    match a
    | let _: MS05G[(MS05MakesTag box & Stringable box)] => "ok"
    else
      "bad"
    end

  fun nested(a: Any ref): String =>
    match a | let _: MS05G[MS05G[MS05G[MS05X box]] val] => "ok" else "bad" end

primitive MS05Make[A]
  fun tuple(): Any ref => MS05G[(A!, U8)]
  fun union(): Any ref => MS05G[(A! | None)]
  fun alias_of_union(): Any ref => MS05G[MS05OrNone[A]!]
  fun union_of_same(): Any ref => MS05G[(A! | MS05X tag)]
  fun lambda(): Any ref => MS05G[{(A!): A!} val]
  fun nested(): Any ref => MS05G[MS05G[MS05G[A!]] val]

primitive MS05Run
  fun apply(out: _SyncOut) =>
    let case_label = "match-aliased-type-argument-inside-type-argument"
    out.push(case_label, "tuple " +
      MS05Matches.tuple(MS05Make[MS05X iso].tuple()))
    out.push(case_label, "union " +
      MS05Matches.union(MS05Make[MS05X iso].union()))
    out.push(case_label, "alias of a union " +
      MS05Matches.union(MS05Make[MS05X iso].alias_of_union()))
    out.push(case_label, "union of the same type " +
      MS05Matches.one(MS05Make[MS05X iso].union_of_same()))
    out.push(case_label, "structural " +
      MS05Matches.structural(MS05G[MS05MakesAlias]))
    out.push(case_label, "recursive " +
      MS05Matches.recursive(MS05G[MS05RecAlias]))
    out.push(case_label, "lambda " +
      MS05Matches.lambda(MS05Make[MS05X iso].lambda()))
    out.push(case_label, "intersection " +
      MS05Matches.intersection(MS05G[(MS05MakesAlias trn! & Stringable trn!)]))
    out.push(case_label, "nested " +
      MS05Matches.nested(MS05Make[MS05X trn].nested()))

class MS06C
class MS06D
primitive MS06K
class MS06Loose
  fun eq(that: (Any box | U8)): Bool => true

primitive MS06P
  fun capture[A: Any #read](x: ((A | MS06C ref), Bool)): String =>
    match x
    | (let b: MS06C box, true) => "box true"
    | (let r: (MS06C box | MS06D box), true) => "C or D true"
    else
      "else"
    end

  fun two_cases[A: Any #read](
    x: ((A | MS06C ref), Bool, (MS06D | MS06K)))
    : String
  =>
    match x
    | (let c: MS06C tag, true, let d: MS06D) => "D"
    | (let c: MS06C tag, true, let k: MS06K) => "K"
    | (let c: MS06C tag, true, _) => "dead"
    else
      "else"
    end

  fun wider[A: Any #read](x: ((A | MS06C ref), Bool, U8)): String =>
    match x
    | (let c: MS06C tag, false, let n: U8) => "false"
    | (let c: MS06C tag, false, let n: (U8 | U16)) => "dead"
    else
      "else"
    end

  fun value[A: Any val](x: ((A | U8), Bool)): String =>
    match x
    | (let u: U8, true) => "u8 true"
    | (let a: MS06C tag, true) => "tag true"
    | (MS06Loose, true) => "loose true"
    else
      "else"
    end

  fun nested[A: Any #read](x: (((A | MS06C ref), Bool), U8)): String =>
    match x
    | ((let b: MS06C box, true), let n: U8) => "nested box"
    | ((let r: (MS06C box | MS06D box), true), let n: U8) => "nested C or D"
    else
      "else"
    end

  fun nested_value[A: Any val](x: (((A | U8), Bool), U8)): String =>
    match x
    | ((let u: U8, true), let n: U8) => "nested u8"
    | ((let a: MS06C tag, true), let n: U8) => "nested tag"
    | ((MS06Loose, true), let n: U8) => "nested loose"
    else
      "else"
    end

  fun other_size[A: Any #read](
    x: (((A | MS06C ref), Bool) | (MS06C ref, Bool, U8)))
    : String
  =>
    match x
    | (let b: MS06C box, true) => "pair box"
    | (let r: (MS06C box | MS06D box), true) => "pair C or D"
    else
      "else"
    end

  fun beside_trait[A: Any #read](
    x: ((A | MS06C ref), (Bool | U8 | Stringable val)))
    : String
  =>
    match x
    | (let b: MS06C box, true) => "beside box"
    | (let r: (MS06C box | MS06D box), true) => "beside C or D"
    else
      "else"
    end

primitive MS06Run
  fun apply(out: _SyncOut) =>
    let case_label = "match-bool-literal-type-arg-capture"
    out.push(case_label, MS06P.capture[MS06D box]((MS06C, true)))
    out.push(case_label, MS06P.capture[MS06D box]((MS06D, true)))
    out.push(case_label, MS06P.capture[MS06D box]((MS06C, false)))
    out.push(case_label, MS06P.two_cases[MS06C val]((MS06C, true, MS06D)))
    out.push(case_label, MS06P.two_cases[MS06C val]((MS06C, true, MS06K)))
    out.push(case_label, MS06P.two_cases[MS06C val]((MS06C, false, MS06K)))
    out.push(case_label, MS06P.wider[MS06C val]((MS06C, false, 1)))
    out.push(case_label, MS06P.wider[MS06C val]((MS06C, true, 1)))
    out.push(case_label, MS06P.value[MS06C val]((U8(1), true)))
    out.push(case_label, MS06P.value[MS06C val]((recover val MS06C end, true)))
    out.push(case_label, MS06P.value[MS06C val]((recover val MS06C end, false)))
    out.push(case_label, MS06P.nested[MS06D box](((MS06C, true), 1)))
    out.push(case_label, MS06P.nested[MS06D box](((MS06D, true), 1)))
    out.push(case_label, MS06P.nested[MS06D box](((MS06C, false), 1)))
    out.push(case_label, MS06P.nested_value[MS06C val](((U8(1), true), 1)))
    out.push(case_label,
      MS06P.nested_value[MS06C val](((recover val MS06C end, true), 1)))
    out.push(case_label,
      MS06P.nested_value[MS06C val](((recover val MS06C end, false), 1)))
    out.push(case_label, MS06P.other_size[MS06D box]((MS06C, true)))
    out.push(case_label, MS06P.other_size[MS06D box]((MS06D, true)))
    out.push(case_label, MS06P.other_size[MS06D box]((MS06C, true, 1)))
    out.push(case_label, MS06P.beside_trait[MS06D box]((MS06C, true)))
    out.push(case_label, MS06P.beside_trait[MS06D box]((MS06D, true)))
    out.push(case_label, MS06P.beside_trait[MS06D box]((MS06C, "s")))

class \nosupertype\ MS07N

primitive MS07G
  fun m[A: (MS07N val | U32)](a: Any val): Bool =>
    match a
    | (let x: A, let y: U32) => true
    else
      false
    end

primitive MS07Run
  fun apply(out: _SyncOut) =>
    let case_label = "match-generic-tuple-pattern-nosupertype-type-argument"
    out.push(case_label, MS07G.m[MS07N val]((U32(1), U32(2))).string())
    out.push(case_label, MS07G.m[U32]((U32(1), U32(2))).string())

class MS08C
class MS08W[X]
class MS08G[A, B, D, E, F, H, I]
trait MS08T[A, B, D, E, F]
class MS08K[A, B, D, E, F] is MS08T[A, B, D, E, F]
class MS08Pair[X, Y]
type MS08Five is (MS08C iso, MS08C iso, MS08C iso, MS08C iso, MS08C iso)
type MS08FiveOf[X] is (X, X, X, X, X)

class MS08Other
trait MS08Provided[X, Y]
class MS08Provides[X: Any #any, Y: Any #any] is MS08Provided[MS08W[X!], Y]

interface MS08Plain[X, Y]
  fun f_ms08(): (MS08W[X], MS08W[Y])
interface MS08Bang[X, Y]
  fun f_ms08(): (MS08W[X!], MS08W[Y])
class MS08Three[X, Y, Z: #any*]

trait MS08T0[X, A, B, D, E, F]
trait MS08T1[X, A, B, D, E, F] is MS08T0[X, A, B, D, E, F]
trait MS08T2[X, A, B, D, E, F] is MS08T1[X, A, B, D, E, F]
trait MS08T3[X, A, B, D, E, F] is MS08T2[X, A, B, D, E, F]
class MS08Deep[X, A, B, D, E, F] is MS08T3[X, A, B, D, E, F]
type MS08Many[X, Y] is MS08G[X, MS08C iso, MS08C iso, MS08C iso, MS08C iso,
  MS08C iso, MS08W[Y] val]

primitive MS08Generic
  fun one_definition[X: Any val](x: (MS08Many[X, MS08C val] val | MS08Many[X,
    MS08C ref] ref))
    : String
  =>
    match x
    | let y: MS08Many[X, MS08C val] val => "val"
    | let y: MS08Many[X, MS08C ref] ref => "ref"
    end

  fun in_a_tuple[X: Any val](
    x: (MS08Pair[(X, MS08C iso, MS08C iso, MS08C iso, MS08C iso),
      MS08W[MS08C val]] val
      | MS08Pair[(X, MS08C iso, MS08C iso, MS08C iso, MS08C iso),
        MS08W[MS08C ref]] ref))
    : String
  =>
    match x
    | let y: MS08Pair[(X, MS08C iso, MS08C iso, MS08C iso, MS08C iso),
      MS08W[MS08C val]] val => "val"
    | let y: MS08Pair[(X, MS08C iso, MS08C iso, MS08C iso, MS08C iso),
      MS08W[MS08C ref]] ref => "ref"
    end

  fun two_definitions[X: Any val](
    x: (MS08K[X, MS08C iso, MS08C iso, MS08C iso, MS08W[MS08C val]] val
      | MS08K[X, MS08C iso, MS08C iso, MS08C iso, MS08W[MS08C ref]] tag))
    : String
  =>
    match x
    | let y: MS08T[X, MS08C iso, MS08C iso, MS08C iso, MS08W[MS08C val]] val =>
      "val"
    else
      "other"
    end

  fun beside_a_tuple[X: Any val](
    x: (MS08Three[(X, MS08C iso, MS08C iso, MS08C iso, MS08C iso, MS08C iso),
      MS08Bang[MS08C iso, X], MS08C iso] tag
      | MS08Three[(X, MS08C iso, MS08C iso, MS08C iso, MS08C iso, MS08C iso),
        MS08Plain[MS08C ref, X], MS08C iso^] val))
    : String
  =>
    match x
    | let y: MS08Three[(X, MS08C iso, MS08C iso, MS08C iso, MS08C iso,
      MS08C iso), MS08Plain[MS08C ref, X],
      MS08C iso^] val => "val"
    else
      "other"
    end

  fun other_class[X: Any #any](
    x: (MS08Provides[MS08FiveOf[MS08C iso], X] tag
      | MS08Provided[MS08W[MS08FiveOf[MS08Other iso]], X] ref))
    : String
  =>
    match x
    | let y: MS08Provided[MS08W[MS08FiveOf[MS08Other iso]], X] ref => "ref"
    else
      "other"
    end

  fun many_traits[X: Any val](
    x: (MS08Deep[X, MS08C iso, MS08C iso, MS08C iso, MS08C iso,
      MS08W[MS08C val]] val
      | MS08Deep[X, MS08C iso, MS08C iso, MS08C iso, MS08C iso,
        MS08W[MS08C ref]] tag))
    : String
  =>
    match x
    | let y: MS08T0[X, MS08C iso, MS08C iso, MS08C iso, MS08C iso,
      MS08W[MS08C val]] val => "val"
    else
      "other"
    end

primitive MS08Order
  fun first(x: (MS08Pair[MS08C val, MS08Five] val | MS08Pair[MS08C ref,
    MS08Five] ref)): String =>
    match x
    | let y: MS08Pair[MS08C val, MS08Five] val => "val"
    | let y: MS08Pair[MS08C ref, MS08Five] ref => "ref"
    end

  fun last(x: (MS08Pair[MS08Five, MS08C val] val | MS08Pair[MS08Five,
    MS08C ref] ref)): String =>
    match x
    | let y: MS08Pair[MS08Five, MS08C val] val => "val"
    | let y: MS08Pair[MS08Five, MS08C ref] ref => "ref"
    end

class MS08FallThrough
  var _kept: (Any ref | None) = None

  fun ref _keep(x: Any ref): Bool =>
    _kept = x
    false

  fun ref apply[X: Any val](x: (MS08Many[X, MS08C val] iso | MS08Many[X,
    MS08C ref] iso))
    : String
  =>
    match consume x
    | let y: MS08Many[X, MS08C val] ref if _keep(y) => "val"
    | let y: MS08Many[X, MS08C ref] iso => "ref"
    else
      "none"
    end

  fun ref many_traits[X: Any val](
    x: (MS08Deep[X, MS08C iso, MS08C iso, MS08C iso, MS08C iso,
      MS08W[MS08C val]] iso
      | MS08Deep[X, MS08C iso, MS08C iso, MS08C iso, MS08C iso,
        MS08W[MS08C ref]] iso))
    : String
  =>
    match consume x
    | let y: MS08T0[X, MS08C iso, MS08C iso, MS08C iso, MS08C iso,
      MS08W[MS08C val]] ref if _keep(y) =>
      "val"
    | let y: MS08Deep[X, MS08C iso, MS08C iso, MS08C iso, MS08C iso,
      MS08W[MS08C ref]] iso => "ref"
    else
      "none"
    end

primitive MS08Run
  fun apply(out: _SyncOut) =>
    let case_label = "match-many-iso-type-args"
    out.push(case_label, MS08Generic.one_definition[U8](
      recover val MS08Many[U8, MS08C val] end))
    out.push(case_label,
      MS08Generic.one_definition[U8](MS08Many[U8, MS08C ref]))
    out.push(case_label, MS08Generic.in_a_tuple[U8](
      recover val MS08Pair[(U8, MS08C iso, MS08C iso, MS08C iso, MS08C iso),
        MS08W[MS08C val]] end))
    out.push(case_label, MS08Generic.in_a_tuple[U8](
      MS08Pair[(U8, MS08C iso, MS08C iso, MS08C iso, MS08C iso),
        MS08W[MS08C ref]]))
    out.push(case_label, MS08Generic.two_definitions[U8](
      recover val MS08K[U8, MS08C iso, MS08C iso, MS08C iso,
        MS08W[MS08C val]] end))
    out.push(case_label, MS08Generic.two_definitions[U8](
      MS08K[U8, MS08C iso, MS08C iso, MS08C iso, MS08W[MS08C ref]]))
    out.push(case_label, MS08Generic.beside_a_tuple[U8](
      MS08Three[(U8, MS08C iso, MS08C iso, MS08C iso, MS08C iso, MS08C iso),
        MS08Bang[MS08C iso, U8], MS08C iso]))
    out.push(case_label,
      MS08Generic.other_class[U8](MS08Provides[MS08FiveOf[MS08C iso], U8]))
    out.push(case_label, MS08Generic.many_traits[U8](
      recover val MS08Deep[U8, MS08C iso, MS08C iso, MS08C iso, MS08C iso,
        MS08W[MS08C val]] end))
    out.push(case_label, MS08Generic.many_traits[U8](
      MS08Deep[U8, MS08C iso, MS08C iso, MS08C iso, MS08C iso,
        MS08W[MS08C ref]]))
    out.push(case_label,
      MS08Order.first(recover val MS08Pair[MS08C val, MS08Five] end))
    out.push(case_label, MS08Order.first(MS08Pair[MS08C ref, MS08Five]))
    out.push(case_label,
      MS08Order.last(recover val MS08Pair[MS08Five, MS08C val] end))
    out.push(case_label, MS08Order.last(MS08Pair[MS08Five, MS08C ref]))
    out.push(case_label,
      MS08FallThrough[U8](recover MS08Many[U8, MS08C ref] end))
    out.push(case_label,
      MS08FallThrough[U8](recover MS08Many[U8, MS08C val] end))
    out.push(case_label, MS08FallThrough.many_traits[U8](
      recover MS08Deep[U8, MS08C iso, MS08C iso, MS08C iso, MS08C iso,
        MS08W[MS08C ref]] end))

class MS09N0
class MS09N1
class MS09N2
class MS09N3
class MS09N4
class MS09N5
class MS09N6
class MS09N7
type MS09E0 is (MS09N0 | MS09N1 | Array[MS09E0] | Array[MS09E1])
type MS09E1 is (MS09N2 | MS09N3 | Array[MS09E1] | Array[MS09E2])
type MS09E2 is (MS09N4 | MS09N5 | Array[MS09E2] | Array[MS09E3])
type MS09E3 is (MS09N6 | MS09N7 | Array[MS09E3] | Array[MS09E0])
struct MS09S[T]
  var n: U8 = 7

struct MS09WithEq[T]
  fun eq(that: MS09WithEq[T] box): Bool => true

class MS09W[T]
  fun capture(x: MS09S[Array[Array[T]]] box): String =>
    match x
    | let s: MS09S[Array[Array[T]]] box => "S " + s.n.string()
    else
      "else"
    end

  fun tuple(x: (MS09S[Array[Array[T]]] box, (U8 | None))): String =>
    match x
    | (let s: MS09S[Array[Array[T]]] box, let n: U8) => "S U8"
    | (let s: MS09S[Array[Array[T]]] box, None) => "S None"
    end

  fun literal(x: (MS09S[Array[Array[T]]] box, U8)): String =>
    match x
    | (let s: MS09S[Array[Array[T]]] box, 1) => "S 1"
    else
      "else"
    end

  fun value(x: MS09WithEq[Array[Array[T]]] box): String =>
    match x
    | MS09WithEq[Array[Array[T]]] => "equal"
    else
      "else"
    end

  fun run(out: _SyncOut) =>
    let case_label = "match-mutually-recursive-type-args-struct"
    out.push(case_label, capture(MS09S[Array[Array[T]]]))
    out.push(case_label, tuple((MS09S[Array[Array[T]]], 1)))
    out.push(case_label, literal((MS09S[Array[Array[T]]], 1)))
    out.push(case_label, value(MS09WithEq[Array[Array[T]]]))

primitive MS09Run
  fun apply(out: _SyncOut) =>
    MS09W[U8].run(out)
    MS09W[MS09E0].run(out)

class MS10N0
class MS10N1
class MS10N2
class MS10N3
class MS10N4
class MS10N5
class MS10N6
class MS10N7
type MS10E0 is (MS10N0 | MS10N1 | Array[MS10E0] | Array[MS10E1])
type MS10E1 is (MS10N2 | MS10N3 | Array[MS10E1] | Array[MS10E2])
type MS10E2 is (MS10N4 | MS10N5 | Array[MS10E2] | Array[MS10E3])
type MS10E3 is (MS10N6 | MS10N7 | Array[MS10E3] | Array[MS10E0])
class MS10G[T]
trait MS10Tr[T]
class MS10K[T] is MS10Tr[T]
class MS10Z
class MS10Named
  let name: String = "a name"

class MS10W[T]
  fun exhaustive(x: (MS10G[Array[Array[T]]] box | MS10Z box | MS10Named box))
    : String =>
    match \exhaustive\ x
    | let g: (MS10G[Array[Array[T]]] box | MS10Z box) => "G or Z"
    | let n: MS10Named box => n.name
    end

  fun with_else(x: (MS10G[Array[Array[T]]] box | MS10Z box | None)): String =>
    match x
    | let g: (MS10G[Array[Array[T]]] box | MS10Z box) => "G or Z"
    else
      "else"
    end

  fun any(x: Any box): String =>
    match x
    | let g: (MS10G[Array[Array[T]]] box | MS10Z box) => "G or Z"
    else
      "else"
    end

  fun with_as(x: (MS10G[Array[Array[T]]] box | MS10Z box | None)): String =>
    try
      x as (MS10G[Array[Array[T]]] box | MS10Z box)
      "as"
    else
      "as error"
    end

  fun tuple(x: ((MS10G[Array[Array[T]]] box | MS10Z box | MS10Named box), U8))
    : String =>
    match \exhaustive\ x
    | (let g: (MS10G[Array[Array[T]]] box | MS10Z box), _) => "tuple G or Z"
    | (let n: MS10Named box, _) => n.name
    end

  fun of_trait(x: (MS10Tr[Array[Array[T]]] box | MS10Named box)): String =>
    match \exhaustive\ x
    | let t: MS10Tr[Array[Array[T]]] box => "Tr"
    | let n: MS10Named box => n.name
    end

  fun dead[A: Any #read, B: Any #read](x: (A | B)): String =>
    match x
    | let g: MS10G[Array[Array[T]]] box => "box"
    | let g: MS10G[Array[Array[T]]] tag => "tag"
    else
      "else"
    end

  fun run(out: _SyncOut) =>
    let case_label = "match-mutually-recursive-type-args-union-pattern"
    out.push(case_label, exhaustive(MS10G[Array[Array[T]]]))
    out.push(case_label, exhaustive(MS10Named))
    out.push(case_label, with_else(MS10G[Array[Array[T]]]))
    out.push(case_label, with_else(None))
    out.push(case_label, any(MS10G[Array[Array[T]]]))
    out.push(case_label, with_as(MS10G[Array[Array[T]]]))
    out.push(case_label, tuple((MS10G[Array[Array[T]]], 1)))
    out.push(case_label, of_trait(MS10K[Array[Array[T]]]))
    out.push(case_label, of_trait(MS10Named))
    out.push(
      case_label,
      dead[Any val, Any ref](recover val MS10G[Array[Array[T]]] end))

primitive MS10Run
  fun apply(out: _SyncOut) =>
    MS10W[U8].run(out)
    MS10W[MS10E0].run(out)

class MS11C
class MS11D
trait val MS11Same
  fun eq(that: Any box): Bool => this is that
  fun ne(that: Any box): Bool => not eq(that)
primitive MS11K is MS11Same
primitive MS11L is MS11Same

trait MS11Tv
trait MS11Tw
primitive MS11M is (MS11Tv & MS11Tw)
  fun eq(that: (MS11Tv box & MS11Tw box)): Bool => this is that
  fun ne(that: (MS11Tv box & MS11Tw box)): Bool => not eq(that)
class MS11E is (MS11Tv & MS11Tw)

primitive MS11N is MS11Tv
  fun eq(that: (MS11N val | MS11D tag)): Bool => this is that
  fun ne(that: (MS11N val | MS11D tag)): Bool => not eq(that)

primitive MS11P
  fun f[A: Any #read](x: ((A | MS11C ref), (MS11K | MS11L))): String =>
    match x
    | (let b: MS11C box, MS11K) => "box K"
    | (let r: (MS11C box | MS11D box), MS11K) => "C or D K"
    else
      "else"
    end

  fun beside_value[A: Any #read](
    x: ((A | MS11C ref), (MS11K | MS11L), U8))
    : String
  =>
    match x
    | (let b: MS11C box, MS11K, _) => "box K"
    | (let r: (MS11C box | MS11D box), MS11K, 1) => "C or D K"
    else
      "else"
    end

  fun nested[A: Any #read](
    x: (((A | MS11C ref), (MS11K | MS11L), U8), U8))
    : String
  =>
    match x
    | ((let b: MS11C box, MS11K, _), _) => "box K"
    | ((let r: (MS11C box | MS11D box), MS11K, 1), _) => "C or D K"
    else
      "else"
    end

  fun intersection[A: Any #read](
    x: ((A | MS11C ref), (MS11M | MS11E ref)))
    : String
  =>
    match x
    | (let b: MS11C box, MS11M) => "box M"
    | (let r: (MS11C box | MS11D box), MS11M) => "C or D M"
    else
      "else"
    end

  fun one_member[A: Any val](x: (A | None)): String =>
    match x
    | MS11N => "N"
    else
      "else"
    end

primitive MS11Run
  fun apply(out: _SyncOut) =>
    let case_label = "match-primitive-with-wider-eq-type-arg-capture"
    out.push(case_label, MS11P.f[MS11D box]((MS11C, MS11K)))
    out.push(case_label, MS11P.f[MS11D box]((MS11D, MS11K)))
    out.push(case_label, MS11P.f[MS11D box]((MS11C, MS11L)))
    out.push(case_label, MS11P.beside_value[MS11D box]((MS11C, MS11K, 1)))
    out.push(case_label, MS11P.beside_value[MS11D box]((MS11D, MS11K, 1)))
    out.push(case_label, MS11P.beside_value[MS11D box]((MS11C, MS11L, 1)))
    out.push(case_label, MS11P.nested[MS11D box](((MS11C, MS11K, 1), 1)))
    out.push(case_label, MS11P.nested[MS11D box](((MS11D, MS11K, 1), 1)))
    out.push(case_label, MS11P.nested[MS11D box](((MS11C, MS11L, 1), 1)))
    out.push(case_label, MS11P.intersection[MS11D box]((MS11C, MS11M)))
    out.push(case_label, MS11P.intersection[MS11D box]((MS11D, MS11M)))
    out.push(case_label, MS11P.intersection[MS11D box]((MS11C, MS11E)))
    out.push(case_label, MS11P.one_member[MS11N](MS11N))
    out.push(case_label, MS11P.one_member[MS11Tv val](MS11N))

class MS12W[A]

interface MS12GrowTwo[A]
  fun f_ms12(): MS12GrowTwo[MS12W[A]]

interface MS12GrowThree[A]
  fun f_ms12(): MS12GrowThree[MS12W[A]]

type MS12Two is MS12GrowTwo[U8]
type MS12Three is MS12GrowThree[U8]

class MS12X

struct MS12S[T: #any*, U]
  var n: U8 = 7

class MS12HasThree
  let s: MS12S[MS12X iso^, MS12Three] = MS12S[MS12X iso^, MS12Three]

primitive MS12P
  fun f_ms12(x: ((MS12S[MS12X iso, MS12Two] ref, U8) | None)): String =>
    match x
    | (let s: MS12S[MS12X iso, MS12Two] ref, let n: U8) => "S"
    else
      "else"
    end

primitive MS12Run
  fun apply(out: _SyncOut) =>
    let case_label =
      "match-struct-beside-undecided-type-args-of-other-ephemerality"
    out.push(case_label, MS12S[MS12X iso^, MS12Two].n.string())
    out.push(case_label, Array[MS12HasThree].size().string())
    out.push(case_label, MS12P.f_ms12((MS12S[MS12X iso, MS12Two], 1)))

class MS13W[A]

interface MS13GrowTwo[A]
  fun f_ms13(): MS13GrowTwo[MS13W[A]]

interface MS13GrowThree[A]
  fun f_ms13(): MS13GrowThree[MS13W[A]]

type MS13Two is MS13GrowTwo[U8]
type MS13Three is MS13GrowThree[U8]

struct MS13S[T, U]
  var n: U8 = 7

primitive MS13P
  fun f_ms13(x: ((MS13S[MS13Three, U8] ref, U8) | None)): String =>
    match x
    | (let s: MS13S[MS13Three, U8] ref, let n: U8) => "S"
    else
      "else"
    end

primitive MS13Run
  fun apply(out: _SyncOut) =>
    let case_label = "match-struct-second-type-arg-past-divergence-guard"
    out.push(case_label, MS13P.f_ms13((MS13S[MS13Three, U8], 1)))
    out.push(case_label, MS13S[MS13Two, U16].n.string())

trait MS14T1
trait MS14T2

struct MS14S[A]
  var x: U64 = 7

primitive MS14Run
  fun apply(out: _SyncOut) =>
    let case_label = "match-struct-type-arg-member-order"
    out.push(case_label, f((MS14S[(MS14T1 & MS14T2)], 1)))
    out.push(case_label, f((MS14S[(MS14T2 & MS14T1)], 1)))
    out.push(case_label, f(None))

  fun f(x: ((MS14S[(MS14T1 & MS14T2)] ref, U8) | None)): String =>
    match x
    | (let s: MS14S[(MS14T2 & MS14T1)] ref, let n: U8) => "S " + s.x.string()
    else
      "None"
    end

class MS15X
class MS15Y

struct MS15S[A: #any*]
  var v: A!
  new create(v': A!) => v = consume v'

primitive MS15P
  fun f(x: ((MS15S[(MS15Y iso | MS15X iso)] ref, U8) | (MS15S[String] ref, U8)))
    : String =>
    match x
    | (let s: MS15S[(MS15X iso | MS15Y iso)] ref, let n: U8) => "xy"
    | (let s: MS15S[String] ref, let n: U8) => "string " + s.v
    end

// Do not reorder: keep calls in MS15Run in order so ponyc reaches
// MS15S[(MS15Y iso^ | MS15X iso^)] before MS15S[(MS15Y iso | MS15X iso)].
primitive MS15Run
  fun apply(out: _SyncOut) =>
    let case_label = "match-struct-type-arg-member-order-ephemeral-first"
    out.push(case_label,
      Array[MS15S[(MS15Y iso^ | MS15X iso^)]].size().string())
    out.push(case_label,
      MS15P.f((MS15S[(MS15Y iso | MS15X iso)](recover MS15X end), 1)))
    out.push(case_label, MS15P.f((MS15S[String]("s"), 1)))

class MS16X
class MS16Y

struct MS16S[A: #any*]
  var v: A!
  new create(v': A!) => v = consume v'

primitive MS16P
  fun f(x: ((MS16S[(MS16Y iso | MS16X iso)] ref, U8) | (MS16S[String] ref, U8)))
    : String =>
    match x
    | (let s: MS16S[(MS16X iso | MS16Y iso)] ref, let n: U8) => "xy"
    | (let s: MS16S[String] ref, let n: U8) => "string " + s.v
    end

// Do not reorder: keep calls in MS16Run in order so ponyc reaches
// MS16S[(MS16Y iso | MS16X iso)] before MS16S[(MS16Y iso^ | MS16X iso^)].
primitive MS16Run
  fun apply(out: _SyncOut) =>
    let case_label = "match-struct-type-arg-member-order-ephemeral-last"
    out.push(case_label,
      MS16P.f((MS16S[(MS16Y iso | MS16X iso)](recover MS16X end), 1)))
    out.push(case_label, MS16P.f((MS16S[String]("s"), 1)))
    out.push(case_label,
      Array[MS16S[(MS16Y iso^ | MS16X iso^)]].size().string())

class MS17W[A: #any*]

struct MS17S[A: #any*]
  var x: U64 = 7

type MS17R is (U8 | MS17W[MS17R] iso^)

primitive MS17P
  fun f(x: ((MS17S[(U8 | MS17W[MS17R] iso^)] ref, U8) | (MS17S[U8] ref, U8)))
    : String =>
    match x
    | (let s: MS17S[MS17R] ref, let n: U8) => "alias"
    | (let s: MS17S[U8] ref, let n: U8) => "u8"
    end

primitive MS17Run
  fun apply(out: _SyncOut) =>
    let case_label = "match-struct-type-arg-recursive-alias-ephemeral"
    out.push(case_label, MS17P.f((MS17S[(U8 | MS17W[MS17R] iso^)], 1)))
    out.push(case_label, MS17P.f((MS17S[U8], 1)))
    out.push(case_label, Array[MS17S[(U8 | MS17W[MS17R] iso)]].size().string())

struct val MS18Box[A: Any val]
  let v: A
  new val create(v': A) => v = v'

struct MS18Counter[A]
  var n: U64 = 7

type MS18Tagged is (MS18Counter[U8] tag, U8)
type MS18Writable is (MS18Counter[U16] ref, U8)

class MS18Main
  let _label: String = "match-struct-type-args-in-tuple-member"
  let _out: _SyncOut

  new create(out: _SyncOut) =>
    _out = out
    by_match((MS18Box[U64](42), 1))
    by_match((MS18Box[String]("text"), 2))
    by_as((MS18Box[U64](42), 1))
    by_as((MS18Box[String]("text"), 2))

    let mine: MS18Counter[U8] ref = MS18Counter[U8]
    let shared: MS18Counter[U8] tag = mine
    write((shared, 1))
    _out.push(_label, "the tagged counter holds " + mine.n.string())
    write((MS18Counter[U16], 2))

  fun ref by_match(x: ((MS18Box[U64] val, U8) | (MS18Box[String] val, U8))) =>
    match x
    | (let s: MS18Box[String] val, let n: U8) =>
      _out.push(_label, "match: String " + s.v)
    | (let u: MS18Box[U64] val, let n: U8) =>
      _out.push(_label, "match: U64 " + u.v.string())
    end

  fun ref by_as(x: ((MS18Box[U64] val, U8) | (MS18Box[String] val, U8))) =>
    try
      (let s: MS18Box[String] val, let n: U8) = x as (MS18Box[String] val, U8)
      _out.push(_label, "as: String " + s.v)
    else
      _out.push(_label, "as: not a String")
    end

  fun ref write(x: (MS18Tagged | MS18Writable)) =>
    match x
    | (let c: MS18Counter[U16] ref, let n: U8) =>
      c.n = 9
      _out.push(_label, "wrote " + c.n.string())
    else
      _out.push(_label, "not writable")
    end

primitive MS18Run
  fun apply(out: _SyncOut) =>
    MS18Main(out)

class MS19W[A: #any*]

struct MS19S[A: #any*]
  var x: U64 = 7

type MS19R is (U8 | MS19W[MS19R] iso^)

primitive MS19P
  fun f(x: ((MS19S[(U8 | MS19W[MS19R] iso^)] ref, U8) | (MS19S[U8] ref, U8)))
    : String =>
    match x
    | (let s: MS19S[MS19R] ref, let n: U8) => "r"
    | (let s: MS19S[U8] ref, let n: U8) => "u8"
    end

primitive MS19Run
  fun apply(out: _SyncOut) =>
    let case_label = "match-struct-type-args-recursive-alias-unfolded"
    out.push(case_label, MS19P.f((MS19S[(U8 | MS19W[MS19R] iso^)], 1)))
    out.push(case_label, MS19P.f((MS19S[U8], 1)))
    out.push(case_label, Array[MS19S[(U8 | MS19W[MS19R] iso)]].size().string())

class MS20C
class MS20X
class MS20Y
class MS20Z

struct MS20S[A: #any*]
  var x: U64 = 7

type MS20SXY is MS20S[(MS20Y iso^ | MS20X iso^)]
type MS20SXYZ is MS20S[(MS20X iso | MS20Y iso | MS20Z iso)]
type MS20SU8 is MS20S[((MS20X iso | MS20Y iso), U8)]
type MS20SU16 is MS20S[((MS20Y iso | MS20X iso), U16)]

primitive MS20P
  fun capability(x: ((MS20S[MS20C ref] ref, U8) | (MS20S[MS20C iso^] ref, U8)))
    : String =>
    match x
    | (let s: MS20S[MS20C iso^] ref, let n: U8) => "iso"
    | (let s: MS20S[MS20C ref] ref, let n: U8) => "ref"
    end

  fun members(x: ((MS20SXY ref, U8) | (MS20SXYZ ref, U8))): String =>
    match x
    | (let s: MS20SXYZ ref, let n: U8) => "xyz"
    | (let s: MS20SXY ref, let n: U8) => "xy"
    end

  fun tuple_arg(x: ((MS20SU8 ref, U8) | (MS20SU16 ref, U8))): String =>
    match x
    | (let s: MS20SU8 ref, let n: U8) => "u8"
    | (let s: MS20SU16 ref, let n: U8) => "u16"
    end

primitive MS20Run
  fun apply(out: _SyncOut) =>
    let case_label = "match-struct-type-args-stay-apart"
    out.push(case_label, MS20P.capability((MS20S[MS20C ref], 1)))
    out.push(case_label, MS20P.capability((MS20S[MS20C iso^], 1)))
    out.push(case_label,
      MS20P.members((MS20S[(MS20X iso | MS20Y iso | MS20Z iso)], 1)))
    out.push(case_label, MS20P.members((MS20S[(MS20Y iso^ | MS20X iso^)], 1)))
    out.push(case_label,
      MS20P.tuple_arg((MS20S[((MS20X iso | MS20Y iso), U8)], 1)))
    out.push(case_label,
      MS20P.tuple_arg((MS20S[((MS20Y iso | MS20X iso), U8)], 1)))
    out.push(case_label,
      MS20P.tuple_arg((MS20S[((MS20Y iso | MS20X iso), U16)], 1)))
    out.push(case_label,
      Array[MS20S[((MS20Y iso^ | MS20X iso^), U8)]].size().string())

trait MS21I
class MS21T is MS21I
  let n: U64 = 0x4141414141

struct MS21S[A: #any*]
  var v: A!
  new create(v': A!) => v = consume v'

class MS21Holder[A: Any #any]
  let arr: Array[MS21S[(A^ | MS21I iso^)]] = Array[MS21S[(A^ | MS21I iso^)]]

primitive MS21Q[A: Any #any]
  fun mk(a: A): (MS21S[(A | MS21I iso)], U8) =>
    (MS21S[(A | MS21I iso)](consume a), 1)

primitive MS21P
  fun exhaustive(x: ((MS21S[MS21I iso] ref, U8) | (MS21S[String] ref, U8)))
    : String =>
    match x
    | (let s: MS21S[MS21I iso] ref, let n: U8) => "I"
    | (let s: MS21S[String] ref, let n: U8) => "string " + s.v
    end

  fun with_else(x: ((MS21S[MS21I iso] ref, U8) | None)): String =>
    match x
    | (let s: MS21S[MS21I iso] ref, let n: U8) => "I"
    else
      "else"
    end

  fun more_members(x: ((MS21S[(MS21I iso | MS21T iso)] ref, U8) | None))
    : String =>
    match x
    | (let s: MS21S[(MS21T iso | MS21I iso)] ref, let n: U8) => "I"
    else
      "else"
    end

// Do not reorder: keep field h on MS21Main so ponyc reaches it
// before MS21P.exhaustive.
class MS21Main
  let h: MS21Holder[MS21T iso] = MS21Holder[MS21T iso]

  new create(out: _SyncOut) =>
    let case_label = "match-struct-union-type-arg-same-member-ephemeral"
    out.push(case_label,
      MS21P.exhaustive(MS21Q[MS21T iso].mk(recover MS21T end)))
    out.push(case_label,
      MS21P.exhaustive((MS21S[MS21I iso](recover MS21T end), 1)))
    out.push(case_label, MS21P.exhaustive((MS21S[String]("s"), 1)))
    out.push(case_label,
      MS21P.with_else(MS21Q[MS21T iso].mk(recover MS21T end)))
    out.push(case_label,
      MS21P.more_members(MS21Q[MS21T iso].mk(recover MS21T end)))
    out.push(case_label,
      MS21P.more_members((MS21S[(MS21I iso | MS21T iso)](recover MS21T end),
        1)))
    out.push(case_label, h.arr.size().string())

primitive MS21Run
  fun apply(out: _SyncOut) =>
    MS21Main(out)

class \nosupertype\ MS22N
  new create() => None

primitive MS22Run
  fun apply(out: _SyncOut) =>
    let case_label = "match-tuple-pattern-nosupertype-element-from-union"
    let u: (Any val | (MS22N val, U32)) = (recover val MS22N end, U32(1))
    match u
    | (let n: MS22N val, let v: U32) =>
      out.push(case_label, "tuple: " + v.string())
    else
      out.push(case_label, "tuple: no match")
    end

    let s: (Any ref | (String ref, MS22N ref)) = (String, MS22N)
    match s
    | (let a: String ref, let n: MS22N ref) =>
      out.push(case_label, "ref first: matched")
    end

    let t: (Any ref | (MS22N ref, String ref)) = (MS22N, String)
    match t
    | (let n: MS22N ref, let a: String ref) =>
      out.push(case_label, "ref last: matched")
    end

class \nosupertype\ MS23N
  new val create() => None

primitive MS23Run
  fun apply(out: _SyncOut) =>
    let case_label = "match-tuple-with-nosupertype-element-against-any-pattern"
    let w: ((MS23N val, U32) | U32) = (MS23N, U32(2))
    match w
    | let a: Any val => out.push(case_label, "any: matched")
    else
      out.push(case_label, "any: no match")
    end

class MS24Opt[A: Any val]
  fun show(v: (A | None)): String =>
    match \exhaustive\ consume v
    | let a: A => "some"
    | None => "none"
    end

class MS24Either[A: Any val, B: Any val]
  fun show(v: (A | B | None)): String =>
    match \exhaustive\ consume v
    | let a: A => "left"
    | let b: B => "right"
    | None => "none"
    end

class MS24Cat

primitive MS24Run
  fun apply(out: _SyncOut) =>
    let case_label = "match-type-arg-takes-values-of-later-case"
    out.push(case_label, MS24Opt[Stringable val].show(U8(3)))
    out.push(case_label, MS24Opt[Stringable val].show(None))
    out.push(case_label, MS24Opt[Any val].show("x"))
    out.push(case_label, MS24Opt[U8].show(None))
    out.push(case_label,
      MS24Either[MS24Cat val, Stringable val].show(recover MS24Cat end))
    out.push(case_label, MS24Either[MS24Cat val, Stringable val].show(None))

class val MS25Failure
class MS25C
class MS25E is MS25I
trait MS25I

type MS25Opt[A: Any val] is (A | None | MS25Failure)

primitive MS25P
  fun two_unions[A: Any val](
    x: ((A | None | MS25Failure), (U8 | None)))
    : String
  =>
    match x
    | (let a: A!, let u: U8) => "value u8"
    | (let a: A!, None) => "value none"
    | (None, _) => "none"
    | (let e: MS25Failure, _) => "failure"
    end

  fun bools[A: Any val](x: ((A | None | MS25Failure), Bool)): String =>
    match x
    | (let a: A!, true) => "value true"
    | (let a: A!, false) => "value false"
    | (None, _) => "none"
    | (let e: MS25Failure, _) => "failure"
    end

  fun with_else[A: Any val](x: ((A | None | MS25Failure), U8)): String =>
    match x
    | (let a: A!, let n: U8) => "value"
    | (None, _) => "none"
    else
      "failure"
    end

  fun wide_second[A: Any val](x: ((A | None | MS25Failure), Any val)): String =>
    match x
    | (let a: A!, let n: Any val) => "value"
    | (None, let u: U8) => "none"
    | (None, _) => "none any"
    | (let e: MS25Failure, _) => "failure"
    end

  fun other_second[A: Any val](x: ((A | None | MS25Failure), U8)): String =>
    match x
    | (let a: A!, let n: U8) => "value"
    | (None, let s: Stringable) => "none"
    | (let e: MS25Failure, _) => "failure"
    end

  fun alias[A: Any val](x: (MS25Opt[A], U8)): String =>
    match x
    | (let a: A!, let n: U8) => "value"
    | (let o: None, _) => "none"
    | (let e: MS25Failure, _) => "failure"
    end

  fun first_takes_c[A: Any #read](x: ((A | MS25C ref), U8)): String =>
    match x
    | (let c: MS25C box, let n: U8) => "C"
    | (let i: MS25I box, let n: U8) => "I"
    else
      "else"
    end

  fun one_bool[A: Any #read](x: (Bool, (A | MS25C ref))): String =>
    match x
    | (true, let c: MS25C box) => "true"
    | (true, let c: MS25C tag) => "true again"
    else
      "else"
    end

trait MS25Tr[A: Any val]
  fun g(x: ((A | None | MS25Failure), U8)): String =>
    match x
    | (let a: A!, let n: U8) => "value"
    | (None, _) => "none"
    | (let e: MS25Failure, _) => "failure"
    end

class MS25K is MS25Tr[Stringable val]

primitive MS25Run
  fun apply(out: _SyncOut) =>
    let case_label = "match-type-arg-takes-values-of-later-tuple-case"
    out.push(case_label, MS25P.two_unions[Stringable val]((U8(1), U8(1))))
    out.push(case_label, MS25P.two_unions[Stringable val]((None, None)))
    out.push(case_label, MS25P.two_unions[Stringable val]((MS25Failure, U8(1))))
    out.push(case_label, MS25P.two_unions[Stringable val]((MS25Failure, None)))
    out.push(case_label, MS25P.bools[Stringable val]((U8(1), true)))
    out.push(case_label, MS25P.bools[Stringable val]((None, false)))
    out.push(case_label, MS25P.bools[Stringable val]((MS25Failure, true)))
    out.push(case_label, MS25P.with_else[Stringable val]((None, 1)))
    out.push(case_label, MS25P.with_else[Stringable val]((MS25Failure, 1)))
    out.push(case_label, MS25P.wide_second[Stringable val]((None, U8(1))))
    out.push(case_label,
      MS25P.wide_second[Stringable val]((MS25Failure, U8(1))))
    out.push(case_label, MS25P.other_second[Stringable val]((None, 1)))
    out.push(case_label, MS25P.other_second[Stringable val]((MS25Failure, 1)))
    out.push(case_label, MS25P.alias[Stringable val]((None, 1)))
    out.push(case_label, MS25P.alias[Stringable val]((MS25Failure, 1)))
    out.push(case_label,
      MS25P.first_takes_c[MS25E val]((recover val MS25E end, 1)))
    out.push(case_label, MS25P.first_takes_c[MS25E val]((MS25C, 1)))
    out.push(case_label, MS25P.one_bool[MS25C box]((true, MS25C)))
    out.push(case_label, MS25P.one_bool[MS25C box]((false, MS25C)))
    out.push(case_label, MS25K.g((None, 1)))
    out.push(case_label, MS25K.g((MS25Failure, 1)))

class MS26C
class MS26D
class val MS26Failure

type MS26Rest is (MS26Inner | None)
type MS26Inner is (MS26C ref | U8)

primitive MS26P
  fun show[A: Any val](x: (A | None | MS26Failure)): String =>
    match \exhaustive\ x
    | let a: A! => "value"
    | None => "none"
    | let f: MS26Failure => "failure"
    end

  fun show_else[A: Any val](x: (A | None | MS26Failure)): String =>
    match x
    | let a: A! => "value"
    | None => "none"
    else
      "failure"
    end

  fun box_first[A: Any #read](x: (A | MS26C ref | None)): String =>
    match x
    | let b: MS26C box => "box"
    | let r: MS26C tag => "tag"
    else
      "else"
    end

  fun any_first[A: Any #read](x: (A | Any ref)): String =>
    match x
    | let b: MS26C box => "box"
    | let r: MS26C tag => "tag"
    else
      "else"
    end

  fun left_d[A: Any #read](x: (A | MS26C ref)): String =>
    match x
    | let b: MS26C box => "box"
    | let r: (MS26C box | MS26D box) => "C or D"
    else
      "else"
    end

  fun left_none[A: Any #read](x: (A | MS26C ref | None)): String =>
    match x
    | let b: MS26C box => "box"
    | let r: (MS26C box | MS26D box) => "C or D"
    else
      "else"
    end

  fun left_in_aliases[A: Any #read](x: (A | MS26Rest)): String =>
    match x
    | let b: MS26C box => "box"
    | let r: (MS26C box | MS26D box) => "C or D"
    else
      "else"
    end

primitive MS26Run
  fun apply(out: _SyncOut) =>
    let case_label = "match-type-arg-capture-in-partly-covered-match"
    out.push(case_label, MS26P.show[String]("s"))
    out.push(case_label, MS26P.show[String](None))
    out.push(case_label, MS26P.show[String](MS26Failure))
    out.push(case_label, MS26P.show[Stringable val]("s"))
    out.push(case_label, MS26P.show[Stringable val](None))
    out.push(case_label, MS26P.show[Stringable val](MS26Failure))
    out.push(case_label, MS26P.show_else[Stringable val](None))
    out.push(case_label, MS26P.show_else[Stringable val](MS26Failure))
    out.push(case_label, MS26P.box_first[MS26C box](MS26C))
    out.push(case_label, MS26P.box_first[MS26C box](None))
    out.push(case_label, MS26P.any_first[Any box](MS26C))
    out.push(case_label, MS26P.any_first[Any box](MS26D))
    out.push(case_label, MS26P.left_d[MS26D box](MS26C))
    out.push(case_label, MS26P.left_d[MS26D box](MS26D))
    out.push(case_label, MS26P.left_none[MS26C box](MS26C))
    out.push(case_label, MS26P.left_none[MS26C box](None))
    out.push(case_label, MS26P.left_in_aliases[MS26C box](MS26C))
    out.push(case_label, MS26P.left_in_aliases[MS26C box](None))

trait MS27Tr
class MS27C is MS27Tr
class MS27D is MS27Tr
trait val MS27Same
  fun eq(that: Any box): Bool => this is that
  fun ne(that: Any box): Bool => not eq(that)
primitive MS27K is MS27Same
primitive MS27L is MS27Same

primitive MS27P
  fun alone[A: #any*](make: {(): A^} val): String =>
    match make()
    | let c: MS27C tag => "C"
    | let r: A! => "A"
    end

  fun in_tuple[A: #any*](make: {(): (A^, Bool)} val): String =>
    match make()
    | (let c: MS27C tag, true) => "C"
    | (let r: A!, true) => "A"
    else
      "else"
    end

  fun beside_trait[A: Any #any*, B](make: {(): (A^ | B^)} val): String =>
    match make()
    | let c: MS27C tag => "C"
    | let r: A tag => "A"
    else
      "else"
    end

  fun beside_primitive[A: #any*](make: {(): (A^, (MS27K | MS27L))} val)
    : String =>
    match make()
    | (let c: MS27C tag, MS27K) => "C K"
    | (let r: A!, MS27K) => "A K"
    else
      "else"
    end

primitive MS27Run
  fun apply(out: _SyncOut) =>
    let case_label = "match-type-arg-ephemeral-after-taken-type"
    out.push(case_label,
      MS27P.alone[MS27C iso^]({(): MS27C iso^ => recover iso MS27C end }))
    out.push(case_label, MS27P.in_tuple[MS27C iso^]({(): (MS27C iso^, Bool) =>
      (recover iso MS27C end, true) }))
    out.push(case_label, MS27P.in_tuple[MS27C iso^]({(): (MS27C iso^, Bool) =>
      (recover iso MS27C end, false) }))
    out.push(
      case_label,
      MS27P.beside_trait[MS27C iso^, MS27Tr box](
        {(): (MS27C iso^ | MS27Tr box) => MS27C }))
    out.push(
      case_label,
      MS27P.beside_trait[MS27C iso^, MS27Tr box](
        {(): (MS27C iso^ | MS27Tr box) => MS27D }))
    out.push(case_label,
      MS27P.beside_primitive[MS27C iso^]({(): (MS27C iso^, (MS27K | MS27L)) =>
      (recover iso MS27C end, MS27K) }))
    out.push(case_label,
      MS27P.beside_primitive[MS27C iso^]({(): (MS27C iso^, (MS27K | MS27L)) =>
      (recover iso MS27C end, MS27L) }))

class MS28X

trait MS28T[A: #any*]
  fun name(): String

trait MS28Q
  fun qname(): String => " and Q"

class MS28ClassEph is MS28T[MS28X iso^]
  fun name(): String => "ClassEph"

class MS28ClassPlain is MS28T[MS28X iso]
  fun name(): String => "ClassPlain"

trait MS28TraitEph is MS28T[MS28X iso^]
class MS28HasTraitEph is MS28TraitEph
  fun name(): String => "HasTraitEph"

trait MS28TraitPlain is (MS28T[MS28X iso] & MS28Q)
class MS28HasTraitPlain is MS28TraitPlain
  fun name(): String => "HasTraitPlain"

primitive MS28Hold
  fun plain(x: Any ref): (MS28T[MS28X iso] ref | None) =>
    match x | let t: MS28T[MS28X iso] ref => t end

  fun eph(x: Any ref): (MS28T[MS28X iso^] ref | None) =>
    match x | let t: MS28T[MS28X iso^] ref => t end

primitive MS28Match
  fun plain(x: MS28T[MS28X iso] ref): String =>
    match x
    | let k: MS28TraitEph ref => "trait " + k.name()
    else
      "else " + x.name()
    end

  fun eph(x: MS28T[MS28X iso^] ref): String =>
    match x
    | let k: MS28TraitPlain ref => "trait " + k.name() + k.qname()
    else
      "else " + x.name()
    end

primitive MS28Run
  fun apply(out: _SyncOut) =>
    let case_label = "match-type-provided-except-for-ephemeral"
    let all: Array[Any ref] =
      [MS28ClassEph; MS28ClassPlain; MS28HasTraitEph; MS28HasTraitPlain]

    for a in all.values() do
      match MS28Hold.plain(a)
      | let t: MS28T[MS28X iso] ref =>
        out.push(case_label, "plain: " + MS28Match.plain(t))
      end

      match MS28Hold.eph(a)
      | let t: MS28T[MS28X iso^] ref =>
        out.push(case_label, "eph: " + MS28Match.eph(t))
      end
    end

// A struct and a bare lambda as type arguments of builtin types and of aliases,
// and in a tuple in a class of the program.
type MS29F is @{(U64): U64}
type MS29Many[A] is Array[A]
type MS29Null[A] is NullablePointer[A]

struct MS29S
  var n: U64
  new create(n': U64) => n = n'

class MS29Holder[A]
  let value: A
  new create(value': A) => value = consume value'
  fun any(): (this->A | None) => value

class MS29Matcher[A: #read]
  fun apply(value: A): String =>
    match value
    | (let f: MS29F, let n: U8 box) => "lambda " + f(n.u64()).string()
    | (let f: @{(U64, U64): U64}, let n: U8 box) =>
      "other lambda " + f(n.u64(), 1).string()
    | (let s: MS29S box, let n: U8 box) => "struct " + n.string()
    else
      "no match"
    end

primitive MS29Run
  fun apply(out: _SyncOut) =>
    _structs(out, "struct-as-type-argument")
    _bare_lambdas(out, "bare-lambda-as-type-argument")
    _tuples(out, "bare-lambda-in-tuple-type-argument")

  fun _structs(out: _SyncOut, case_label: String) =>
    let structs: MS29Many[MS29S] = [MS29S(1); MS29S(2)]
    let values: Iterator[MS29S] = structs.values()
    for s in values do
      out.push(case_label, "Iterator: " + s.n.string())
    end
    let pairs: Iterator[(USize, MS29S)] = structs.pairs()
    for (i, s) in pairs do
      out.push(case_label, "pairs: " + i.string() + " " + s.n.string())
    end
    let seq: Seq[MS29S] = structs
    try out.push(case_label, "Seq: " + seq(1)?.n.string()) end
    let null = MS29Null[MS29S](MS29S(4))
    try out.push(case_label, "NullablePointer: " + null()?.n.string()) end

  fun _bare_lambdas(out: _SyncOut, case_label: String) =>
    let lambdas: MS29Many[MS29F] = [@{(x: U64): U64 => x + 1}
      @{(x: U64): U64 => x * 3}]
    let values: Iterator[MS29F] = lambdas.values()
    for f in values do
      out.push(case_label, "Iterator: " + f(10).string())
    end
    let pairs: Iterator[(USize, MS29F)] = lambdas.pairs()
    for (i, f) in pairs do
      out.push(case_label, "pairs: " + i.string() + " " + f(20).string())
    end
    let seq: ReadSeq[MS29F] = lambdas
    try out.push(case_label, "ReadSeq: " + seq(0)?(30).string()) end

  fun _tuples(out: _SyncOut, case_label: String) =>
    let twice: MS29F = @{(x: U64): U64 => x * 2}
    let held = MS29Holder[(MS29F, U8)]((twice, 5))
    let either = MS29Holder[((MS29F, U8) | None)]((twice, 6))
    out.push(case_label, "field: " +
      held.value._1(held.value._2.u64()).string())
    match either.value
    | (let f: MS29F, let n: U8) =>
      out.push(case_label, "match on a union: " + f(n.u64()).string())
    end
    match held.any()
    | (let f: MS29F, let n: U8) =>
      out.push(case_label, "match on a boxed tuple: " + f(n.u64() + 2).string())
    end

    let matched = "match on a type parameter: "
    out.push(case_label, matched + MS29Matcher[(MS29F, U8)]((twice, 8)))
    let sum = @{(x: U64, y: U64): U64 => x + y}
    out.push(case_label, matched +
      MS29Matcher[(@{(U64, U64): U64}, U8)]((sum, 8)))
    out.push(case_label, matched + MS29Matcher[(MS29S, U8)]((MS29S(1), 8)))
    out.push(case_label, matched + MS29Matcher[(MS29F, String)]((twice, "8")))
    out.push(case_label, matched + MS29Matcher[U8](8))
