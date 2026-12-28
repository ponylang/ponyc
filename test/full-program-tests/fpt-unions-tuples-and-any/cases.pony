type UA01Id[X] is X
type UA01Aliased[X: #any*] is Array[X!]
type UA01Turn[X: #any*, Y: #any*] is (None | X! | Array[UA01Turn[Y, X]])
type UA01Swap[X, Y] is (X | Array[UA01Swap[Y, X]])
type UA01Nest[X] is (None | X | Array[UA01Nest[X]] val)

primitive UA01Q
  fun id[A: Any ref](): String =>
    iftype A <: Array[Array[U32] ref] ref then "U32" else "other" end

  fun swap[A](): String =>
    iftype A <: Array[UA01Swap[String, U32]] ref then "U32" else "other" end

  fun aliased(x: Any ref): String =>
    match x
    | let _: Array[UA01Aliased[String iso]] => "iso!"
    | let _: Array[UA01Aliased[String iso^]] => "iso"
    else "other" end

  fun turn(x: Any ref): String =>
    match x
    | let _: Array[UA01Turn[U8, String iso]] => "iso!"
    | let _: Array[UA01Turn[U8, String iso^]] => "iso"
    else "other" end

primitive UA01Run
  fun apply(out: _SyncOut) =>
    let case_label = "alias-in-type-argument-keeps-types-apart"
    out.push(case_label, UA01Q.id[Array[UA01Id[Array[UA01Id[String]]]]]())
    out.push(case_label, UA01Q.id[Array[UA01Id[Array[UA01Id[U32]]]]]())
    out.push(case_label, UA01Q.swap[Array[UA01Swap[String, Bool]]]())
    out.push(case_label, UA01Q.swap[Array[UA01Swap[String, U32]]]())
    out.push(case_label, UA01Q.aliased(Array[UA01Aliased[String iso^]]))
    out.push(case_label, UA01Q.aliased(Array[UA01Aliased[String iso]]))
    out.push(case_label, UA01Q.turn(Array[UA01Turn[U8, String iso^]]))
    out.push(case_label, UA01Q.turn(Array[UA01Turn[U8, String iso]]))

    let nest: UA01Nest[UA01Nest[String]] =
      recover val [as UA01Nest[String]: "inner"] end
    match nest
    | None => out.push(case_label, "None")
    | let a: Array[UA01Nest[UA01Nest[String]]] val =>
      out.push(case_label, "array of " + a.size().string())
    | let s: String => out.push(case_label, "String")
    end

class _UA02Fields
  var pair: (Array[U32] ref, U8) = ([1], 2)
  var other: (Array[U32] ref, U8) = ([3], 4)
  var nested: ((Array[U32] ref, Bool), Bool) = (([5], true), false)
  var unused: (Array[U32] ref, U16) = ([17], 18)

  fun trn replace(): Any box =>
    pair = (recover [6] end, 7)

class UA02Main
  let _label: String = "assignment-result-tuple-as-interface"
  let _out: _SyncOut

  new create(out: _SyncOut) =>
    _out = out

    let fields: _UA02Fields trn = recover trn _UA02Fields end
    let old: Any box = (fields.pair = (recover [8] end, 9))
    _show("trn", old)
    _show("new value", fields.pair)

    let both: Any box =
      ((fields.pair, fields.other) =
        ((recover [10] end, 11), (recover [12] end, 13)))
    match both
    | ((let a: Array[U32] box, let b: U8 box),
      (let c: Array[U32] box, let d: U8 box)) =>
      _print("two fields",
        _first(a) + " " + b.string() + " " + _first(c) + " " + d.string())
    else
      _print("two fields", "wrong type")
    end

    let old_nested: Any box =
      (fields.nested = ((recover [14] end, false), true))
    match old_nested
    | ((let a: Array[U32] box, let b: Bool box), let c: Bool box) =>
      _print("nested", _first(a) + " " + b.string() + " " + c.string())
    else
      _print("nested", "wrong type")
    end

    _show("returned", (recover trn _UA02Fields end).replace())

    fields.unused = (recover [19] end, 20)
    _print("unused", _first(fields.unused._1) + " " + fields.unused._2.string())

    let isolated: _UA02Fields iso = recover iso _UA02Fields end
    let opaque: Any tag = (isolated.pair = (recover [15] end, 16))
    _print("iso", if opaque is None then "none" else "tuple" end)

  fun ref _first(a: Array[U32] box): String =>
    try a(0)?.string() else "empty" end

  fun ref _show(name: String, a: Any box) =>
    match a
    | (let x: Array[U32] box, let y: U8 box) =>
      _print(name, _first(x) + " " + y.string())
    else
      _print(name, "wrong type")
    end

  fun ref _print(name: String, value: String) =>
    _out.push(_label, name + ": " + value)

primitive UA02Run
  fun apply(out: _SyncOut) =>
    UA02Main(out)

interface val UA03Out[X: Any val]
  fun out_ua03(): X

class val UA03Cell[X: Any val] is Stringable
  let _x: X
  new val create(x: X) => _x = x
  fun out_ua03(): X => _x
  fun string(): String iso^ => "cell".clone()

type UA03Cells is UA03Cell[
  UA03Cell[UA03Cell[UA03Cell[UA03Cell[UA03Cell[UA03Cell[U8]]]]]]]
type UA03Outs is UA03Out[
  UA03Out[UA03Out[UA03Out[UA03Out[UA03Out[UA03Out[U8]]]]]]]

primitive UA03Run
  fun apply(out: _SyncOut) =>
    let case_label = "deeply-nested-generic-as-interface"
    let cells: UA03Cells =
      UA03Cell[UA03Cell[UA03Cell[UA03Cell[UA03Cell[UA03Cell[UA03Cell[U8]]]]]]](
        UA03Cell[UA03Cell[UA03Cell[UA03Cell[UA03Cell[UA03Cell[U8]]]]]](
          UA03Cell[UA03Cell[UA03Cell[UA03Cell[UA03Cell[U8]]]]](
            UA03Cell[UA03Cell[UA03Cell[UA03Cell[U8]]]](
              UA03Cell[
                UA03Cell[
                  UA03Cell[U8]]](UA03Cell[UA03Cell[U8]](UA03Cell[U8](7)))))))
    let outs: UA03Outs = cells
    let any: Any val = cells

    let called =
      outs.out_ua03().out_ua03().out_ua03().out_ua03().out_ua03().out_ua03()
        .out_ua03()
    let matched =
      match any
      | let o: UA03Outs =>
        o.out_ua03().out_ua03().out_ua03().out_ua03().out_ua03().out_ua03()
          .out_ua03()
      else 0
      end
    let other =
      match any
      | let o: UA03Out[
        UA03Out[UA03Out[UA03Out[UA03Out[UA03Out[UA03Out[U16]]]]]]] => true
      else false
      end

    if (called == 7) and (matched == 7) and not other then
      out.exit(case_label, 1)
    else
      out.push(case_label, called.string() + " " + matched.string() + " " +
        other.string())
    end

interface val UA04Mid
  fun turn_ua04(): UA04Mid
  fun swap_ua04(): UA04Mid

interface val UA04R5[V0, V1, V2, V3, V4]
  fun turn_ua04(): UA04R5[V1, V2, V3, V4, V0]
  fun swap_ua04(): UA04R5[V1, V0, V2, V3, V4]

interface val UA04R3[V0, V1, V2]
  fun turn_ua04(): UA04R3[V1, V2, V0]
  fun swap_ua04(): UA04R3[V1, V0, V2]

type UA04One is UA04Mid
type UA04Two is UA04R5[U8, U16, U32, U64, U128]
type UA04Three is UA04R3[U8, U16, U32]

trait val UA04Tr[T]
  fun g(): U32

class val UA04E[T] is UA04Tr[T]
  new val create() => None
  fun g(): U32 => 9

class val UA04Other[T] is UA04Tr[T]
  new val create() => None
  fun g(): U32 => 1

trait val UA04Tl[T]
  fun g(): U32

class val UA04Late[T] is UA04Tl[T]
  new val create() => None
  fun g(): U32 => 8

class val UA04OtherLate[T] is UA04Tl[T]
  new val create() => None
  fun g(): U32 => 1

primitive UA04First
  fun e_as_three(x: Any val): String =>
    match x
    | let e: UA04E[UA04Three] => call(e)
    else
      "no match"
    end

  fun other(): String => call(UA04Other[UA04Three])
  fun call(t: UA04Tr[UA04Three]): String => t.g().string()

primitive UA04Second
  fun late_as_three(x: Any val): String =>
    match x
    | let l: UA04Late[UA04Three] => call(l)
    else
      "no match"
    end

  fun call(t: UA04Tl[UA04Three]): String => t.g().string()

primitive UA04MakeLate
  fun apply(): Any val => UA04Late[UA04Two]

primitive UA04Connect
  fun apply(): (Any val, Any val) => (UA04E[UA04One], UA04Late[UA04One])

// Do not reorder: keep calls in UA04Run in order to preserve reach order.
primitive UA04Run
  fun apply(out: _SyncOut) =>
    let case_label = "equivalent-types-call-their-own-method"
    out.push(case_label, UA04First.e_as_three(UA04E[UA04Two]))
    out.push(case_label, UA04First.other())
    out.push(case_label, UA04Second.call(UA04OtherLate[UA04Three]))
    out.push(case_label, UA04Second.call(UA04Late[UA04Three]))
    out.push(case_label, UA04Second.late_as_three(UA04MakeLate()))
    let ones = UA04Connect()
    if (ones._1 is None) or (ones._2 is None) then
      out.push(case_label, "None")
    end

class val UA05A
class val UA05Box[T]
  new val create() => None

type UA05Two is (UA05A | UA05Box[(UA05A | UA05Box[UA05Two])])
type UA05Three is (UA05A |
  UA05Box[(UA05A | UA05Box[(UA05A | UA05Box[UA05Three])])])

trait val UA05Tr[T]
  fun g(): U32

class val UA05C[T] is UA05Tr[T]
  new val create() => None
  fun g(): U32 => 7

class val UA05D[T] is UA05Tr[T]
  new val create() => None
  fun g(): U32 => 8

primitive UA05M
  fun three(x: Any val): String =>
    match x
    | let t: UA05Tr[UA05Three] => "matched " + t.g().string()
    else
      "no match"
    end

  fun two(x: Any val): String =>
    match x
    | let t: UA05Tr[UA05Two] => "matched " + t.g().string()
    else
      "no match"
    end

  fun call_three(t: UA05Tr[UA05Three]): String => t.g().string()
  fun call_two(t: UA05Tr[UA05Two]): String => t.g().string()

// Do not reorder: keep calls in UA05Run in order to preserve reach order.
primitive UA05Run
  fun apply(out: _SyncOut) =>
    let case_label = "equivalent-types-provide-the-traits-of-each"
    out.push(case_label, UA05M.three(UA05C[UA05Three]))
    out.push(case_label, UA05M.call_three(UA05C[UA05Three]))
    let other_c: Any val = UA05C[UA05Two]
    out.push(case_label, UA05M.two(UA05D[UA05Two]))
    out.push(case_label, UA05M.call_two(UA05D[UA05Two]))
    let other_d: Any val = UA05D[UA05Three]
    if (other_c is None) or (other_d is None) then
      out.push(case_label, "None")
    end

interface val UA06Mid
  fun turn_ua06(): UA06Mid
  fun swap_ua06(): UA06Mid

interface val UA06R5[V0, V1, V2, V3, V4]
  fun turn_ua06(): UA06R5[V1, V2, V3, V4, V0]
  fun swap_ua06(): UA06R5[V1, V0, V2, V3, V4]

interface val UA06R3[V0, V1, V2]
  fun turn_ua06(): UA06R3[V1, V2, V0]
  fun swap_ua06(): UA06R3[V1, V0, V2]

type UA06One is UA06Mid
type UA06Two is UA06R5[U8, U16, U32, U64, U128]
type UA06Three is UA06R3[U8, U16, U32]

class val UA06C[A]
  let n: U32 = 42

type UA06Pairs is ((U64, UA06C[UA06Three]) | (String, UA06C[UA06Three]))

trait UA06Tr
  fun f(x: UA06Pairs): String

class UA06K is UA06Tr
  fun f(x: ((U64 | String), UA06C[UA06Three])): String =>
    match x._1
    | let a: U64 => "U64 " + a.string() + " " + x._2.n.string()
    | let b: String => "String " + b + " " + x._2.n.string()
    end

primitive UA06Run
  fun apply(out: _SyncOut) =>
    let case_label = "equivalent-types-unbox-a-tuple-argument"
    let k: UA06Tr = UA06K
    let pairs = [as Any val:
      (U64(7), UA06C[UA06Two])
      ("seven", UA06C[UA06Two])
      (U64(1), UA06C[UA06Three])
      ("one", UA06C[UA06Three])
      (U64(2), UA06C[UA06One])
      ("two", UA06C[UA06One])
    ]
    for pair in pairs.values() do
      match pair
      | let p: UA06Pairs => out.push(case_label, k.f(p))
      else
        out.push(case_label, "no match")
      end
    end

interface UA07A
  fun a_ua07() => None

interface UA07C
  fun c_ua07(): U32

class UA07X
  let _c: U32
  new create(c': U32) => _c = c'
  fun c_ua07(): U32 => _c

// Do not reorder: keep UA07Run declared above UA07Holder so ponyc
// checks field uses before it removes redundant union members.
primitive UA07Run
  fun apply(out: _SyncOut) =>
    let case_label = "field-union-with-redundant-member"
    let h: UA07Holder = UA07Holder
    let old = h.x = UA07X(7)
    let small = h.small = 9
    let pair = h.pair = (3, 4)

    if (old.c_ua07() != 5) or (h.x.c_ua07() != 7) or
      (h.fixed.c_ua07() != 6) then
      out.exit(case_label, 1)
      return
    elseif (small != 1) or (h.small != 9) or (h.after != 2) then
      out.exit(case_label, 2)
      return
    elseif (pair._2 != 2) or (h.pair._1 != 3) or (h.pair._2 != 4) then
      out.exit(case_label, 3)
      return
    elseif not h.nested_is(1, 2, 3) then
      out.exit(case_label, 6)
      return
    elseif h.inner.text != "text" then
      out.exit(case_label, 4)
      return
    elseif UA07Generic[U8](8).value != 8 then
      out.exit(case_label, 5)
      return
    end

    let nested = h.nested = (9, 10)
    if (nested._1 != 1) or (h.nested._1 != 9) or not h.nested_is(9, 10, 3) then
      out.exit(case_label, 7)
      return
    end

    out.push(case_label, "ok")

class UA07Holder
  var x: ((UA07A & UA07C) | UA07C) = UA07X(5)
  let fixed: (UA07C | (UA07A & UA07C)) = UA07X(6)
  var small: (U8 | U8) = 1
  let after: U8 = 2
  var pair: ((U8, U16) | (U8, U16)) = (1, 2)
  var nested: ((U8 | U8), U8) = (1, 2)
  let after_nested: U8 = 3
  embed inner: UA07Inner = UA07Inner

  fun nested_is(a: U8, b: U8, after': U8): Bool =>
    (nested._1 == a) and (nested._2 == b) and (after_nested == after')

class UA07Inner
  let text: (String | String val) = "text"

class UA07Generic[T: U8]
  let value: (T | T)
  new create(v: T) => value = v

trait UA08T
  fun f(): Any val

class val UA08C is UA08T
  fun f(): (U16, (UA08C val, U8)) => (1, (UA08C, 7))

class val UA08D is UA08T
  fun f(): U64 => 3

// Do not reorder: keep calls in UA08Run in order to preserve reach order.
primitive UA08Run
  fun apply(out: _SyncOut) =>
    go(out, (1, (UA08C, 7)))
    let d: UA08T val = UA08D
    d.f()

  fun go(out: _SyncOut, p: (U16, (UA08C val, U8))) =>
    let c: UA08T val = p._2._1
    match c.f()
    | (let m: U16, (let x: UA08C val, let n: U8)) =>
      out.push("nested-tuple-result-through-trait-of-element-type", "tuple " +
        m.string() + " " + n.string())
    else
      out.push("nested-tuple-result-through-trait-of-element-type", "wrong")
    end

primitive UA09Run
  fun apply(out: _SyncOut) =>
    let case_label = "parameter-tuple-in-recover-as-interface"
    out.push(case_label, _pair(([1], 2)))
    out.push(case_label, _nested((([3], true), 4)))
    out.push(case_label, _only(([5], 6)))

  fun _pair(x: (Array[U8] ref, U8)): String =>
    recover val
      let a: Any tag = x
      String .> append((a is x).string() + " " + x._2.string())
    end

  fun _nested(x: ((Array[U8] ref, Bool), U8)): String =>
    recover val
      let a: Any tag = x
      let b: Any tag = x._1
      String
        .> append((a is x).string() + " " + (b is x._1).string())
        .> append(" " + x._1._2.string() + " " + x._2.string())
    end

  fun _only(x: (Array[U8] ref, U16)): String =>
    recover val
      let a: Any tag = x
      String .> append(if a is None then "none" else "tuple" end)
    end

type UA10S is (Array[Array[box->UA10S]] | String)

class UA10W[X: Any #any]

trait UA10T
  fun f[A: Any val](): U8
  fun f[A: Any val](): U8 iftype A <: UA10W[box->UA10S] val => 1

class UA10C is UA10T
  fun f[A: Any val](): U8 => 2
  fun f[A: Any val](): U8
    iftype A <: UA10W[(Array[Array[box->UA10S]] box | String)] val => 3

primitive UA10Run
  fun apply(out: _SyncOut) =>
    let case_label = "recursive-alias-with-a-viewpoint-on-itself"
    let leaf: UA10S = "leaf"
    let inner: Array[box->UA10S] = [leaf; "x"]
    let s: UA10S = [inner; Array[box->UA10S]]
    out.push(case_label, "depth " + depth(s).string())

    let body: (Array[Array[box->UA10S]] | String) = s

    match body
    | let a: Array[Array[box->UA10S]] =>
      out.push(case_label, "array of " + a.size().string())
    | let x: String => out.push(case_label, x)
    end

    let any: Any ref = Array[Array[box->UA10S]]

    match any
    | let a: Array[Array[(Array[Array[box->UA10S]] box | String)]] =>
      out.push(case_label, "same type")
    else
      out.push(case_label, "other type")
    end

    match any
    | let a: Array[Array[UA10S]] => out.push(case_label, "same type")
    else
      out.push(case_label, "other type")
    end

    out.push(case_label, "body " + UA10C.f[UA10W[box->UA10S] val]().string())

  fun depth(s: box->UA10S): USize =>
    match s
    | let a: Array[Array[box->UA10S]] box =>
      var n: USize = 1
      for x in a.values() do
        for y in x.values() do n = n + depth(y) end
      end
      n
    | let x: String => 1
    end

interface val UA11Next[Q: Any val, R: Any val]
  fun first_ua11[X: Any val](): UA11Next[X, R]
  fun swap_ua11(): UA11Next[R, Q]
  fun name_ua11(): String

class val UA11Impl[Q: Any val, R: Any val]
  new val create() => None
  fun first_ua11[X: Any val](): UA11Impl[X, R] => UA11Impl[X, R]
  fun swap_ua11(): UA11Impl[R, Q] => UA11Impl[R, Q]
  fun name_ua11(): String => "impl"

class val UA11Other
  let text: String = "other"

class val UA11TakesNext[A: Any val, B: Any val]
  new val create() => None
  fun f_ua11(x: UA11Next[A, B]): UA11Impl[A, B] => UA11Impl[A, B]

class val UA11TakesImpl[A: Any val, B: Any val]
  new val create() => None
  fun f_ua11(x: UA11Impl[A, B]): UA11Next[A, B] => x

class val UA11EqNext[A: Any val, B: Any val]
  new val create() => None
  fun eq(x: UA11Next[A, B]): Bool => true

class val UA11EqImpl[A: Any val, B: Any val]
  new val create() => None
  fun eq(x: UA11Impl[A, B]): Bool => false

class val UA11EqTuple[A: Any val, B: Any val]
  new val create() => None
  fun eq(x: (UA11Next[A, B], U8)): Bool => x._2 == 1

interface val UA11OtherF
  fun f_ua11[Z: String](x: U8): U8

interface val UA11HasF[A: Any val, B: Any val]
  fun f_ua11[Z: Any val](x: UA11Impl[A, B]): UA11Next[A, B]

class val UA11GenericTakesNext[A: Any val, B: Any val]
  new val create() => None
  fun f_ua11[Z: Any val](x: UA11Next[A, B]): UA11Impl[A, B] => UA11Impl[A, B]

class val UA11SpecialImpl[A: Any val, B: Any val, X: Any val]
  new val create() => None
  fun f_ua11(): Any val => None
  fun f_ua11(): (U64, UA11Impl[A, B]) iftype X <: U8 => (7, UA11Impl[A, B])

class val UA11SpecialNext[A: Any val, B: Any val, X: Any val]
  new val create() => None
  fun f_ua11(): Any val => None
  fun f_ua11(): (U64, UA11Next[A, B]) iftype X <: U8 => (8, UA11Impl[A, B])

interface val UA11HasBound[A: Any val, B: Any val]
  fun f_ua11[T: UA11Next[A, B]](t: T, x: (U64 | None)): String

interface val UA11NoBound
  fun f_ua11[T: Any val](t: T, x: U64): String

class val UA11BothBounds
  new val create() => None
  fun f_ua11[T: Any val](t: T, x: (U64 | None)): String =>
    match x
    | let u: U64 => u.string()
    | None => "none"
    end

interface val UA11Plain
  fun first_ua11[X: Any val](): UA11Plain
  fun swap_ua11(): UA11Plain
  fun name_ua11(): String

class val UA11Turn[A: Any val, B: Any val, C: Any val, D: Any val]
  new val create() => None
  fun first_ua11[X: Any val](): UA11Turn[B, C, D, A] => UA11Turn[B, C, D, A]
  fun swap_ua11(): UA11Turn[B, C, D, A] => UA11Turn[B, C, D, A]
  fun name_ua11(): String => "turn"

primitive UA11Show[A: Any val, B: Any val]
  fun apply(out: _SyncOut) =>
    let case_label = "recursive-interface-conversion-in-a-match"
    let i = UA11Impl[A, B]
    out.push(case_label, "one case: " + one_case(i))
    out.push(case_label, "union: " + union(i) + " " + union(UA11Other))
    out.push(case_label, "tuple: " + tuple((i, 1)))
    out.push(case_label, "tuple in a union: " + tuple_in_union((i, 2)))
    out.push(case_label, "as: " + try_as(i))
    out.push(case_label, "call: " + call(UA11TakesNext[A, B]) + " " +
      call(UA11TakesImpl[A, B]))
    out.push(case_label, "eq: " + equal(UA11EqNext[A, B], i) + " " +
      equal(UA11EqImpl[A, B], i))
    out.push(case_label, "tuple value: " + tuple_value((i, 1)) + " " +
      tuple_value((i, 2)))
    out.push(case_label, "intersection: " +
      intersection(UA11GenericTakesNext[A, B]))
    out.push(
      case_label,
      "special: " + special(UA11SpecialImpl[A, B, U8]) + " " +
      special(UA11SpecialNext[A, B, U8]))
    out.push(case_label, "bound: " + bound(UA11BothBounds, None) + " " +
      bound(UA11BothBounds, 3))
    out.push(case_label, "plain: " + plain(UA11Turn[U8, U16, U32, U64]) + " " +
      plain(UA11Other))
    out.push(case_label, "convert: " +
      convert(UA11Turn[U8, U16, U32, U64]).name_ua11())

  fun one_case(i: UA11Impl[A, B]): String =>
    match \exhaustive\ i
    | let n: UA11Next[A, B] => n.name_ua11()
    end

  fun union(i: (UA11Impl[A, B] | UA11Other)): String =>
    match \exhaustive\ i
    | let n: UA11Next[A, B] => n.name_ua11()
    | let o: UA11Other => o.text
    end

  fun tuple(i: (UA11Impl[A, B], U8)): String =>
    match \exhaustive\ i
    | (let n: UA11Next[A, B], let u: U8) => n.name_ua11() + u.string()
    end

  fun tuple_in_union(i: ((UA11Impl[A, B], U8) | None)): String =>
    match \exhaustive\ i
    | (let n: UA11Next[A, B], let u: U8) => n.name_ua11() + u.string()
    | None => "none"
    end

  fun try_as(i: (UA11Impl[A, B] | UA11Other)): String =>
    try (i as UA11Next[A, B]).name_ua11() else "failed" end

  fun call(t: (UA11TakesNext[A, B] | UA11TakesImpl[A, B])): String =>
    t.f_ua11(UA11Impl[A, B]).name_ua11()

  fun equal(
    t: (UA11EqNext[A, B] | UA11EqImpl[A, B]),
    i: UA11Impl[A, B]
  ): String =>
    match i
    | t => "equal"
    else
      "not equal"
    end

  fun tuple_value(i: (UA11Impl[A, B], U8)): String =>
    match i
    | UA11EqTuple[A, B] => "equal"
    else
      "not equal"
    end

  fun intersection(t: (UA11GenericTakesNext[A, B] |
    (UA11OtherF & UA11HasF[A, B])))
    : String
  =>
    t.f_ua11[U8](UA11Impl[A, B]).name_ua11()

  fun special(t: (UA11SpecialImpl[A, B, U8] | UA11SpecialNext[A, B, U8]))
    : String =>
    (let u, let n) = t.f_ua11()
    u.string() + n.name_ua11()

  fun bound(t: (UA11HasBound[A, B] & UA11NoBound), x: (U64 | None)): String =>
    t.f_ua11[UA11Impl[A, B]](UA11Impl[A, B], x)

  fun plain(p: (UA11Plain | UA11Other)): String =>
    match \exhaustive\ p
    | let n: UA11Next[A, B] => n.name_ua11()
    | let o: UA11Other => o.text
    end

  fun convert(p: UA11Plain): UA11Next[A, B] => p

primitive UA11Run
  fun apply(out: _SyncOut) =>
    UA11Show[U8, String](out)

primitive UA12P00
primitive UA12P01
primitive UA12P02
primitive UA12P03
primitive UA12P04
primitive UA12P05
primitive UA12P06
primitive UA12P07
primitive UA12P08
primitive UA12P09
primitive UA12P10
primitive UA12P11
primitive UA12P12
primitive UA12P13
primitive UA12P14
primitive UA12P15
primitive UA12P16
primitive UA12P17
primitive UA12P18
primitive UA12P19
primitive UA12P20
primitive UA12P21
primitive UA12P22
primitive UA12P23
primitive UA12P24
primitive UA12P25
primitive UA12P26
primitive UA12P27
primitive UA12P28
primitive UA12P29

type UA12Large is
  ( UA12P00 | UA12P01 | UA12P02 | UA12P03 | UA12P04 | UA12P05 | UA12P06 |
    UA12P07 | UA12P08 | UA12P09
  | UA12P10 | UA12P11 | UA12P12 | UA12P13 | UA12P14 | UA12P15 | UA12P16 |
    UA12P17 | UA12P18 | UA12P19
  | UA12P20 | UA12P21 | UA12P22 | UA12P23 | UA12P24 | UA12P25 | UA12P26 |
    UA12P27 | UA12P28 | UA12P29 )

interface val UA12Has[A]
  fun get_ua12(): (A | None)

interface val UA12Changes[Q: Any val, R: Any val]
  fun a_ua12(x: (Q, Q, Q, Q, R, R, R, R)): (Q, Q, Q, Q, R, R, R, R)
  fun b_ua12(x: (Q, Q, Q, Q, R, R, R, R)): (Q, Q, Q, Q, R, R, R, R)
  fun bounded_ua12[Y: UA12Has[Q] val](): UA12Changes[Y, R]
  fun next_ua12(): UA12Changes[Any val, R]
  fun name_ua12(): String

class val UA12Changed[Q: Any val, R: Any val]
  new val create() => None
  fun a_ua12(x: (Q, Q, Q, Q, R, R, R, R)): (Q, Q, Q, Q, R, R, R, R) => x
  fun b_ua12(x: (Q, Q, Q, Q, R, R, R, R)): (Q, Q, Q, Q, R, R, R, R) => x
  fun bounded_ua12[Y: UA12Has[Q] val](): UA12Changed[Y, R] => UA12Changed[Y, R]
  fun next_ua12(): UA12Changed[Any val, R] => UA12Changed[Any val, R]
  fun name_ua12(): String => "changed"

class val UA12Other
  let text: String = "other"

primitive UA12Convert[Q: Any val, R: Any val]
  fun apply(): UA12Changes[Q, R] => UA12Changed[Q, R]
  fun or_other(): (UA12Changes[Q, R] | UA12Other) => UA12Changed[Q, R]

primitive UA12Run
  fun apply(out: _SyncOut) =>
    let case_label = "recursive-interface-conversion-with-a-large-union"
    let c = UA12Convert[UA12Large, (UA12Large | None)]()
    out.push(case_label, c.name_ua12())
    out.push(case_label, c.next_ua12().name_ua12())
    match \exhaustive\ UA12Convert[(UA12Large | None), UA12Large].or_other()
    | let t: UA12Changes[(UA12Large | None), UA12Large] =>
      out.push(case_label, "match " + t.name_ua12())
    | let o: UA12Other => out.push(case_label, "match " + o.text)
    end

interface val UA13Next[Q: Any val, R: Any val]
  fun first_ua13[X: Any val](): UA13Next[X, R]
  fun swap_ua13(): UA13Next[R, Q]
  fun name_ua13(): String

class val UA13Impl[Q: Any val, R: Any val]
  new val create() => None
  fun first_ua13[X: Any val](): UA13Impl[X, R] => UA13Impl[X, R]
  fun swap_ua13(): UA13Impl[R, Q] => UA13Impl[R, Q]
  fun name_ua13(): String => "impl"

class val UA13Data
  let s: String = "data"

interface val UA13HasPick
  fun pick_ua13(): UA13Data

class val UA13OnType[T: Any val, N: Any val]
  new val create() => None
  fun pick_ua13(): (UA13Data | None) => None
  fun pick_ua13(): UA13Data iftype T <: N => UA13Data

interface val UA13HasGenericPick[T: Any val]
  fun pick_ua13[S: T](t: S): UA13Data

class val UA13OnMethod[N: Any val]
  new val create() => None
  fun pick_ua13[T: Any val](t: T): (UA13Data | None) => None
  fun pick_ua13[T: Any val](t: T): UA13Data iftype T <: N => UA13Data

primitive UA13Fits[T: Any val, N: Any val]
  fun apply(): String =>
    iftype T <: N then "fits" else "doesn't fit" end

primitive UA13Show[A: Any val, B: Any val]
  fun on_type(): String =>
    let h: UA13HasPick = UA13OnType[UA13Impl[A, B], UA13Next[A, B]]
    h.pick_ua13().s

  fun in_a_body(): String =>
    UA13Fits[UA13Impl[A, B], UA13Next[A, B]]()

  fun on_method(): String =>
    let p: UA13HasGenericPick[UA13Impl[A, B]] = UA13OnMethod[UA13Next[A, B]]
    p.pick_ua13[UA13Impl[A, B]](UA13Impl[A, B]).s

primitive UA13Run
  fun apply(out: _SyncOut) =>
    let case_label = "recursive-interface-conversion-with-a-specialization"
    out.push(case_label, "on type: " + UA13Show[U8, String].on_type())
    out.push(case_label, "on method: " + UA13Show[U8, String].on_method())

    out.push(case_label, "in a body: " + UA13Show[U8, String].in_a_body())

    let a: Any val = UA13OnType[UA13Impl[U8, String], UA13Next[U8, String]]
    match a
    | let h: UA13HasPick => out.push(case_label, "match: " + h.pick_ua13().s)
    else
      out.push(case_label, "no match")
    end

interface val UA14Bounded[Q: Any val, R: Any val]
  fun first_ua14[X: Q](): UA14Bounded[X, R]
  fun swap_ua14(): UA14Bounded[R, Q]
  fun name_ua14(): String

class val UA14BoundedImpl[Q: Any val, R: Any val]
  new val create() => None
  fun first_ua14[X: Q](): UA14BoundedImpl[X, R] => UA14BoundedImpl[X, R]
  fun swap_ua14(): UA14BoundedImpl[R, Q] => UA14BoundedImpl[R, Q]
  fun name_ua14(): String => "bounded"

primitive UA14MakeBounded[B: Any val, A: B]
  fun apply(): UA14Bounded[A, B] => UA14BoundedImpl[A, B]

interface val UA14Replace[Q: Any val, R: Any val]
  fun first_ua14[X: Any val](): UA14Replace[X, R]
  fun second_ua14[X: R](): UA14Replace[Q, X]
  fun name_ua14(): String

class val UA14ReplaceImpl[Q: Any val, R: Any val]
  new val create() => None
  fun first_ua14[X: Any val](): UA14ReplaceImpl[X, R] => UA14ReplaceImpl[X, R]
  fun second_ua14[X: R](): UA14ReplaceImpl[Q, X] => UA14ReplaceImpl[Q, X]
  fun name_ua14(): String => "replace"

interface val UA14Chain[Q: Any val, R: Any val]
  fun next_ua14[X: Q, Y: X](): UA14Chain[Y, Q]
  fun name_ua14(): String

class val UA14ChainImpl[Q: Any val, R: Any val]
  new val create() => None
  fun next_ua14[X: Q, Y: X](): UA14ChainImpl[Y, Q] => UA14ChainImpl[Y, Q]
  fun name_ua14(): String => "chain"

interface val UA14Own[Q: Any val, R: Any val]
  fun next_ua14[Y: Q](): UA14Own[Array[R] val, Y] =>
    let inner: UA14Own[R, Y] = UA14OwnImpl[R, Y]
    inner.name_ua14()
    UA14OwnImpl[Array[R] val, Y]
  fun name_ua14(): String

class val UA14OwnImpl[Q: Any val, R: Any val]
  new val create() => None
  fun next_ua14[Y: Q](): UA14OwnImpl[Array[R] val, Y] =>
    UA14OwnImpl[Array[R] val, Y]
  fun name_ua14(): String => "own"

class val UA14OwnDefault is UA14Own[U8, U16]
  fun name_ua14(): String => "own default"

interface val UA14Holder[A]
  fun held_ua14(): (A | None)

primitive UA14Nothing
  fun held_ua14(): None => None

interface val UA14Hold[Q: Any val, R: Any val]
  fun hold_ua14[X: UA14Holder[R] val](x: X): UA14Hold[X, Q]
  fun name_ua14(): String

class val UA14HoldImpl[Q: Any val, R: Any val]
  new val create() => None
  fun hold_ua14[X: UA14Holder[R] val](x: X): UA14HoldImpl[X, Q] =>
    UA14HoldImpl[X, Q]
  fun name_ua14(): String => "hold"

primitive UA14MakeHold[A: Any val, B: Any val]
  fun apply(): UA14Hold[A, B] => UA14HoldImpl[A, B]

interface val UA14Wide[Q: Any val, R: Any val, S: Any val]
  fun a_ua14(q: Q, r: R, s: S): (Q, R, S)
  fun b_ua14(q: Q, r: R, s: S): (Q, R, S)
  fun c_ua14(q: Q, r: R, s: S): (Q, R, S)
  fun d_ua14(q: Q, r: R, s: S): (Q, R, S)
  fun e_ua14(q: Q, r: R, s: S): (Q, R, S)
  fun hold_ua14[X: UA14Holder[Q] val](): UA14Wide[X, R, S]
  fun any_ua14(): UA14Wide[Any val, R, S]
  fun name_ua14(): String

class val UA14WideImpl[Q: Any val, R: Any val, S: Any val]
  new val create() => None
  fun a_ua14(q: Q, r: R, s: S): (Q, R, S) => (q, r, s)
  fun b_ua14(q: Q, r: R, s: S): (Q, R, S) => (q, r, s)
  fun c_ua14(q: Q, r: R, s: S): (Q, R, S) => (q, r, s)
  fun d_ua14(q: Q, r: R, s: S): (Q, R, S) => (q, r, s)
  fun e_ua14(q: Q, r: R, s: S): (Q, R, S) => (q, r, s)
  fun hold_ua14[X: UA14Holder[Q] val](): UA14WideImpl[X, R, S] =>
    UA14WideImpl[X, R, S]
  fun any_ua14(): UA14WideImpl[Any val, R, S] => UA14WideImpl[Any val, R, S]
  fun name_ua14(): String => "wide"

primitive UA14MakeWide[A: Any val, B: Any val, C: Any val]
  fun apply(): UA14Wide[A, B, C] => UA14WideImpl[A, B, C]

interface val UA14HasTurn
  fun turn_ua14(): (UA14Turn[UA14Deep1, UA14Flat, UA14Flat, UA14Deep1, UA14Flat]
    | UA14Turn[UA14Deep2, UA14Flat, UA14Flat, UA14Deep2, UA14Flat] |
      UA14Turn[UA14Flat, UA14Flat, UA14Flat, UA14Flat, UA14Flat])

interface val UA14Turn[A: UA14HasTurn, B: UA14HasTurn, C: UA14HasTurn,
  D: UA14HasTurn, E: UA14HasTurn]
  fun next_ua14[V: A, W: B, X: C, Y: D, Z: E](): UA14Turn[W, X, V, Z, Y]
  fun any_ua14(): (UA14HasTurn | None)
  fun name_ua14(): String

class val UA14TurnImpl[
  A: UA14HasTurn,
  B: UA14HasTurn,
  C: UA14HasTurn,
  D: UA14HasTurn,
  E: UA14HasTurn]
  new val create() => None
  fun next_ua14[V: A, W: B, X: C, Y: D, Z: E](): UA14TurnImpl[W, X, V, Z, Y] =>
    UA14TurnImpl[W, X, V, Z, Y]
  fun any_ua14(): (A | B | C | D | E | None) => None
  fun name_ua14(): String => "turn"

primitive UA14Deep0
  fun turn_ua14()
    : UA14TurnImpl[UA14Deep1, UA14Flat, UA14Flat, UA14Deep1, UA14Flat] =>
    UA14TurnImpl[UA14Deep1, UA14Flat, UA14Flat, UA14Deep1, UA14Flat]

primitive UA14Deep1
  fun turn_ua14()
    : UA14TurnImpl[UA14Deep2, UA14Flat, UA14Flat, UA14Deep2, UA14Flat] =>
    UA14TurnImpl[UA14Deep2, UA14Flat, UA14Flat, UA14Deep2, UA14Flat]

primitive UA14Deep2
  fun turn_ua14()
    : UA14TurnImpl[UA14Flat, UA14Flat, UA14Flat, UA14Flat, UA14Flat] =>
    UA14TurnImpl[UA14Flat, UA14Flat, UA14Flat, UA14Flat, UA14Flat]

primitive UA14Flat
  fun turn_ua14()
    : UA14TurnImpl[UA14Flat, UA14Flat, UA14Flat, UA14Flat, UA14Flat] =>
    UA14TurnImpl[UA14Flat, UA14Flat, UA14Flat, UA14Flat, UA14Flat]

primitive UA14MakeTurn[Y: UA14HasTurn]
  fun apply(): UA14Turn[Y, UA14Flat, UA14Flat, Y, UA14Flat] =>
    UA14TurnImpl[Y, UA14Flat, UA14Flat, Y, UA14Flat]

primitive UA14Run
  fun apply(out: _SyncOut) =>
    let case_label = "recursive-interface-conversion-with-type-parameters"
    out.push(case_label,
      UA14MakeBounded[Stringable val, String]().swap_ua14().swap_ua14()
      .first_ua14[String]().name_ua14())
    let replace: UA14Replace[String, Any val] = UA14ReplaceImpl[String, Any val]
    out.push(case_label,
      replace.second_ua14[U8]().first_ua14[U16]().first_ua14[U16]().name_ua14())
    let chain: UA14Chain[Stringable val, U8] = UA14ChainImpl[Stringable val, U8]
    out.push(case_label,
      chain.next_ua14[Stringable val, String]().next_ua14[String, String]()
      .name_ua14())
    out.push(case_label, UA14OwnDefault.next_ua14[U8]().name_ua14())
    out.push(
      case_label,
      UA14MakeHold[UA14Nothing, UA14Nothing]()
        .hold_ua14[UA14Nothing](UA14Nothing)
        .hold_ua14[UA14Nothing](UA14Nothing)
        .hold_ua14[UA14Nothing](UA14Nothing)
        .name_ua14())
    let hold: UA14Hold[UA14Nothing, U8] = UA14HoldImpl[UA14Nothing, U8]
    out.push(
      case_label,
      hold
        .hold_ua14[UA14Nothing](UA14Nothing)
        .hold_ua14[UA14Nothing](UA14Nothing)
        .name_ua14())
    let any: Any val = UA14HoldImpl[U8, UA14Nothing]

    match any
    | let h: UA14Hold[U8, UA14Nothing] =>
      out.push(case_label, "matched " + h.name_ua14())
    else
      out.push(case_label, "no match")
    end

    out.push(case_label,
      UA14MakeWide[Number, (Number | None), (Number | String)]().any_ua14()
      .name_ua14())
    let wide: UA14Wide[Number, (Number | None), (Number | String)] =
      UA14WideImpl[Number, (Number | None), (Number | String)]
    out.push(case_label, wide.any_ua14().name_ua14())
    let any_wide: Any val =
      UA14WideImpl[Number, (Number | None), (Number | String)]

    match any_wide
    | let w: UA14Wide[Number, (Number | None), (Number | String)] =>
      out.push(case_label, "matched " + w.name_ua14())
    else
      out.push(case_label, "no match")
    end

    out.push(case_label, UA14MakeTurn[UA14Deep0]().name_ua14())

trait val UA15Version
  fun name(): String

primitive UA15HTTP10 is UA15Version
  fun name(): String => "1.0"

type UA15VersionBox is ((UA15HTTP10 | Any box) & UA15Version box)

trait UA15T1
  fun a(): U64 => 1

trait UA15T2
  fun b(): U64 => 2

class UA15C is (UA15T1 & UA15T2)

type UA15OneOf is (UA15T1 val | UA15T1 box)
type UA15Both is (UA15OneOf & UA15T2 box)
type UA15With[A] is (A & UA15T2 box)

primitive UA15Sum
  fun apply(x: (UA15OneOf & UA15T2 box)): U64 => x.a() + x.b()

primitive UA15Run
  fun apply(out: _SyncOut) =>
    let case_label = "redundant-union-in-intersection"
    let v: UA15VersionBox = UA15HTTP10
    out.push(case_label, "version " + v.name())
    let q: UA15Both = UA15C
    out.push(case_label, "alias " + UA15Sum(q).string())
    let w: UA15With[(UA15T1 val | UA15T1 box)] = UA15C
    out.push(case_label, "generic alias " + (w.a() + w.b()).string())
    let es = Array[((UA15T1 val | UA15T1 box) & UA15T2 box)]
    es.push(UA15C)
    let gs = Array[UA15With[UA15OneOf]]
    gs.push(UA15C)
    for e in es.values() do out.push(case_label, "element " +
      UA15Sum(e).string()) end
    for g in gs.values() do out.push(case_label, "alias element " +
      UA15Sum(g).string()) end

class UA16C

trait UA16T[A: Any #any]
  fun f(): String => "other"
  fun f(): String iftype A <: Array[(UA16C ref | UA16C box)] ref => "both"

class UA16K[A: Any #any] is UA16T[A]

trait UA16Kind[A: Any #read, B: Any #read]
  fun kind(): String => "other"
  fun kind(): String iftype A <: B => "fits"

class UA16Impl[A: Any #read] is UA16Kind[A, UA16ReadC]
  new create() => None

primitive UA16Name[A]

primitive UA16P
  fun which(x: (Array[UA16C box] | Array[UA16ReadC])): String =>
    match x
    | let a: Array[UA16C box] => "box"
    | let a: Array[(UA16C box | UA16C ref)] => "both"
    end

  fun flipped(x: (Array[UA16ReadC] | Array[UA16C box])): String => which(x)

primitive UA16Run
  fun apply(out: _SyncOut) =>
    let case_label = "redundant-union-picks-specialization-and-case"
    out.push(case_label, UA16K[Array[UA16ReadC] ref].f() + " " +
      UA16K[Array[UA16C box] ref].f())
    out.push(case_label, UA16Impl[UA16C ref].kind() + " " +
      UA16Impl[UA16C box].kind())
    out.push(case_label, UA16P.which(Array[UA16ReadC]) + " " +
      UA16P.which(Array[UA16C box]))

    let c: UA16C box = UA16C
    out.push(case_label, UA16P.which([c]) + " " + UA16P.flipped([c]))

    let a: Any = UA16Name[(UA16C ref | UA16C box)]
    let b: Any = UA16Name[UA16C box]
    let d: Any = UA16Name[(UA16C box | UA16C ref)]
    out.push(case_label, (a is b).string() + " " + (a is d).string())

type UA16ReadC is (UA16C ref | UA16C box)

interface UA17T[A, B, C]
  fun drop_ua17(): UA17T[A, None, B]
  fun swap_ua17(): UA17T[B, A, B]
  fun name_ua17(): String

class UA17G[A, B, C]
  new create() => None
  fun drop_ua17(): UA17G[A, None, B] => UA17G[A, None, B]
  fun swap_ua17(): UA17G[B, A, B] => UA17G[B, A, B]
  fun name_ua17(): String => "G"

// Do not reorder: keep calls in UA17Run in order to preserve reach order.
primitive UA17Run
  fun apply(out: _SyncOut) =>
    let case_label = "reordered-type-arguments-as-interface"
    let t: UA17T[None, String, None] = UA17G[None, String, None]
    let u = t.swap_ua17()
    let any: Any ref = UA17G[None, String, None].swap_ua17()
    let matched =
      match any
      | let v: UA17T[String, None, String] =>
        v.drop_ua17().swap_ua17().name_ua17()
      else ""
      end

    if (t.name_ua17() == "G") and (u.name_ua17() == "G") and
      (u.drop_ua17().name_ua17() == "G") and
      (matched == "G")
    then
      out.exit(case_label, 1)
    else
      out.push(case_label, "matched=" + matched)
    end

type _UA18PairUnion is ((String iso^, String iso^) | (String iso^, U32))

class _UA18Holder
  var f: String iso

  new create(s: String iso) =>
    f = consume s

class _UA18Box
  let v: U32

  new create(v': U32) =>
    v = v'

class _UA18Embedded
  embed a: _UA18Box
  embed b: _UA18Box

  new create() =>
    (a, b) = (_UA18Box(10), _UA18Box(20))

class UA18Main
  var _count: USize = 0
  var _field: String iso = recover String .> append("f0") end
  let _h1: _UA18Holder = _UA18Holder(recover String .> append("h1") end)
  let _h2: _UA18Holder = _UA18Holder(recover String .> append("h2") end)

  fun ref _next(): _UA18Holder ref =>
    _count = _count + 1
    if (_count % 2) == 1 then _h1 else _h2 end

  fun _mk_union(b: Bool): _UA18PairUnion =>
    if b then
      (recover String .> append("u1") end, recover String .> append("u2") end)
    else
      (recover String .> append("u3") end, U32(7))
    end

  fun _mk_str_union(b: Bool)
    : ((String iso^, String iso^) | (String iso^, None))
  =>
    if b then
      (recover String .> append("s1") end, recover String .> append("s2") end)
    else
      (recover String .> append("s3") end, None)
    end

  fun _mk_int_union(b: Bool): ((U32, U32) | (I32, U32)) =>
    if b then (U32(1), U32(2)) else (I32(3), U32(4)) end

  fun ref _check_repeated_iso(): Bool =>
    var y: String iso = recover String .> append("y0") end
    let p: (String iso, String iso) =
      ((y, y) = (recover String .> append("y1") end,
        recover String .> append("y2") end))
    (let a: String iso, let b: String iso) = consume p
    a.append("-mut")
    let a': String val = consume a
    let b': String val = consume b
    let y': String val = y = recover String end
    (a' isnt b') and (a' == "y0-mut") and (b' == "y1") and (y' == "y2")

  fun ref _check_repeated_trn(): Bool =>
    var t: String trn = recover trn String .> append("t0") end
    let p: (String trn, String trn) =
      ((t, t) = (recover trn String .> append("t1") end,
        recover trn String .> append("t2") end))
    (let a: String trn, let b: String trn) = consume p
    let a_val: String val = consume a
    b.append("-mut")
    let b_val: String val = consume b
    let t_val: String val = t = recover trn String end
    (a_val isnt b_val) and (a_val == "t0") and (b_val == "t1-mut") and
      (t_val == "t2")

  fun ref _check_repeated_fields(): Bool =>
    let p1: (String iso, String iso) =
      ((_field, _field) = (recover String .> append("f1") end,
        recover String .> append("f2") end))
    (let a: String iso, let b: String iso) = consume p1
    a.append("!")
    let a': String val = consume a
    let b': String val = consume b

    let p2: (String iso, String iso) =
      ((this._field, _field) = (recover String .> append("f3") end,
        recover String .> append("f4") end))
    (let c: String iso, let d: String iso) = consume p2
    c.append("!")
    let c': String val = consume c
    let d': String val = consume d
    let cur: String val = _field = recover String end

    (a' isnt b') and (a' == "f0!") and (b' == "f1") and
      (c' isnt d') and (c' == "f2!") and (d' == "f3") and (cur == "f4")

  fun ref _check_nested_and_aliased(): Bool =>
    var y: String iso = recover String .> append("n0") end
    var z: String iso = recover String .> append("z0") end
    let p: (String iso, (String iso, String iso)) =
      ((y, (y, z)) = (recover String .> append("n1") end,
        (recover String .> append("n2") end,
          recover String .> append("z1") end)))
    (let a: String iso, (let b: String iso, let c: String iso)) = consume p
    a.append("-a")
    b.append("-b")
    let a': String val = consume a
    let b': String val = consume b
    let c': String val = consume c
    let y': String val = y = recover String end
    let z': String val = z = recover String end

    let c1 = _UA18Holder(recover String .> append("a0") end)
    let c2 = c1
    let q: (String iso, String iso) =
      ((c1.f, c2.f) = (recover String .> append("a1") end,
        recover String .> append("a2") end))
    (let q1: String iso, let q2: String iso) = consume q
    q1.append("-q")
    let q1': String val = consume q1
    let q2': String val = consume q2
    let rem: String val = c1.f = recover String end

    (a' isnt b') and (a' == "n0-a") and (b' == "n1-b") and (c' == "z0") and
      (y' == "n2") and (z' == "z1") and (q1' isnt q2') and
      (q1' == "a0-q") and (q2' == "a1") and (rem == "a2")

  fun ref _check_receiver_eval_once(): Bool =>
    var z: U8 = 0
    _count = 0
    (let old_f: String iso, let old_z: U8) =
      ((_next().f, z) = (recover String .> append("new1") end, U8(1)))
    old_f.append("-mut")
    let old_f': String val = consume old_f
    let c1 = _count
    let h1_after = _h1.f.clone()
    let h2_after = _h2.f.clone()

    (_next().f, z) = (recover String .> append("new2") end, U8(2))
    let c2 = _count
    let h2_after2 = _h2.f.clone()

    (_next().f, _) = (recover String .> append("new3") end, U8(3))
    let c3 = _count
    (_next().f, (z, _)) = (recover String .> append("new4") end, (U8(4), U8(5)))
    let c4 = _count

    (c1 == 1) and (old_z == 0) and (old_f' == "h1-mut") and
      (h1_after == "new1") and (h2_after == "h2") and (c2 == 2) and
      (h2_after2 == "new2") and (c3 == 3) and (c4 == 4) and (z == 4)

  fun ref _check_union_and_control_flow(pick: Bool): Bool =>
    var y: (String iso | None) = recover String .> append("v0") end
    let pu: ((String iso | None), (String iso | None)) =
      ((y, y) = _mk_str_union(pick))
    (let u1: (String iso | None), let u2: (String iso | None)) = consume pu
    let u_ok =
      if pick then
        match (consume u1, consume u2, y = None)
        | (let a: String iso, let b: String iso, let c: String iso) =>
          a.append("!")
          let a': String val = consume a
          let b': String val = consume b
          let c': String val = consume c
          (a' isnt b') and (a' == "v0!") and (b' == "s1") and (c' == "s2")
        else
          false
        end
      else
        match (consume u1, consume u2, y = None)
        | (let a: String iso, let b: String iso, None) =>
          a.append("!")
          let a': String val = consume a
          let b': String val = consume b
          (a' isnt b') and (a' == "v0!") and (b' == "s3")
        else
          false
        end
      end

    var s: String iso = recover String .> append("t0") end
    var v: (String iso | U32) = U32(9)
    let h_a = _UA18Holder(recover String .> append("ha") end)
    let h_b = _UA18Holder(recover String .> append("hb") end)
    (let old_h: String iso, let old_v: (String iso | U32)) =
      (((if pick then h_a else h_b end).f, v) = _mk_union(pick))
    let old_h': String val = consume old_h
    let h_ok =
      if pick then
        (old_h' == "ha") and (h_a.f.clone() == "u1") and (h_b.f.clone() == "hb")
      else
        (old_h' == "hb") and (h_b.f.clone() == "u3") and (h_a.f.clone() == "ha")
      end
    let v_ok =
      if pick then
        match (consume old_v, v = U32(0))
        | (let a: U32, let b: String iso) =>
          let b': String val = consume b
          (a == 9) and (b' == "u2")
        else
          false
        end
      else
        match (consume old_v, v = U32(0))
        | (let a: U32, let b: U32) => (a == 9) and (b == 7)
        else
          false
        end
      end

    var n_head: String iso = recover String .> append("nh0") end
    var n_elem: (String iso | U32) = U32(4)
    let nested_old: (String iso, (String iso, (String iso | U32))) =
      ((n_head, (s, n_elem)) =
        (recover String .> append("nh1") end, _mk_union(pick)))
    (let oh: String iso, (let os: String iso, let oe: (String iso | U32))) =
      consume nested_old
    let oh': String val = consume oh
    let os': String val = consume os
    let nh_new: String val = n_head = recover String end
    let s_new: String val = s = recover String end
    let oe_ok = match consume oe
    | let x: U32 => x == 4
    else
      false
    end
    let n_elem_ok =
      if pick then
        match (n_elem = U32(0))
        | let x: String iso =>
          let x': String val = consume x
          (s_new == "u1") and (x' == "u2")
        else
          false
        end
      else
        match (n_elem = U32(0))
        | let x: U32 => (s_new == "u3") and (x == 7)
        else
          false
        end
      end

    var flag = true
    var num: U32 = 11
    (let old_flag: Bool, let old_num: U32) = ((flag, num) = (false, U32(22)))

    (let la, let lb) = _mk_union(pick)
    let la': String val = consume la
    let l_ok =
      if pick then
        match consume lb
        | let x: String iso =>
          let x': String val = consume x
          (la' == "u1") and (x' == "u2")
        else
          false
        end
      else
        match consume lb
        | let x: U32 => (la' == "u3") and (x == 7)
        else
          false
        end
      end

    var dc_x: U32 = 0
    (let _: (U32 | None), dc_x) = (U32(1), U32(2))
    let dc1_ok = dc_x == 2
    (let _: ((U32 | I32), U32), dc_x) = (_mk_int_union(pick), U32(5))
    let dc2_ok = dc_x == 5

    let emb = _UA18Embedded

    u_ok and h_ok and v_ok and (oh' == "nh0") and (os' == "t0") and
      (nh_new == "nh1") and oe_ok and n_elem_ok and
      old_flag and (not flag) and (old_num == 11) and (num == 22) and
      l_ok and dc1_ok and dc2_ok and (emb.a.v == 10) and (emb.b.v == 20)

  new create(env: Env, out: _SyncOut) =>
    let case_label = "tuple-assignment-eval-once"
    let runtime_true = env.args.size() > 0
    if _check_repeated_iso() and _check_repeated_trn() and
      _check_repeated_fields() and _check_nested_and_aliased() and
      _check_receiver_eval_once() and
      _check_union_and_control_flow(runtime_true) and
      _check_union_and_control_flow(not runtime_true)
    then
      out.exit(case_label, 1)
    end

primitive UA18Run
  fun apply(env: Env, out: _SyncOut) =>
    UA18Main(env, out)

trait val UA19P
  fun f(x: Any val): U32

trait val UA19B
  fun f(x: (U8, U8)): U32

trait val UA19C
  fun f(x: ((U8, U8) | (U8, U16))): U32

class val UA19Both is (UA19P & UA19B)
  fun f(x: Any val): U32 => 0

class val UA19D is (UA19B & UA19C)
  fun f(x: (U8, (U8 | U16))): U32 => x._1.u32()
  fun val hop(): U32 => UA19Use(this)

primitive UA19Use
  fun apply(c: UA19C): U32 => c.f((U8(5), U8(2)))

// Do not reorder: keep calls in UA19Run in order to preserve reach order.
primitive UA19Run
  fun apply(out: _SyncOut) =>
    go(UA19Both)
    later(out)

  fun go(x: (UA19P & UA19B)) => x.f("s")

  fun later(out: _SyncOut) =>
    out.push("tuple-parameter-behind-an-any-parameter", UA19D.hop().string())

trait UA20T
  fun f(): Any val

class val UA20C is UA20T
  fun f(): (UA20C val, U8) => (UA20C, 7)

class val UA20D is UA20T
  fun f(): U64 => 3

// Do not reorder: keep calls in UA20Run in order to preserve reach order.
primitive UA20Run
  fun apply(out: _SyncOut) =>
    go(out, (UA20C, 7))
    let d: UA20T val = UA20D
    d.f()

  fun go(out: _SyncOut, p: (UA20C val, U8)) =>
    let c: UA20T val = p._1
    match c.f()
    | (let x: UA20C val, let n: U8) =>
      out.push("tuple-result-through-trait-of-element-type", "tuple " +
        n.string())
    else
      out.push("tuple-result-through-trait-of-element-type", "wrong")
    end

class val UA21Foo

trait val UA21P
  fun one(): (UA21Foo, U8)
  fun nested(): ((UA21Foo, U8), U8)
  fun partial(): (UA21Foo, U8) ?
  fun both_partial(): (UA21Foo, U8) ?
  fun any(): (UA21Foo, U8)
  fun none(): (UA21Foo, U8)

trait val UA21B
  fun one(): ((UA21Foo, U8) | (Stringable val, U8))
  fun nested(): (((UA21Foo, U8) | (Stringable val, U8)), U8)
  fun partial(): ((UA21Foo, U8) | (Stringable val, U8)) ?
  fun both_partial(): ((UA21Foo, U8) | (Stringable val, U8)) ?
  fun any(): Any val
  fun none(): Any val

trait val UA21C
  fun one(): (Stringable val, U8)
  fun nested(): ((Stringable val, U8), U8)
  fun partial(): (Stringable val, U8) ?
  fun both_partial(): (Stringable val, U8) ?
  fun any(): Any val
  fun none(): Any val

class val UA21Both is (UA21P & UA21B)
  fun one(): (UA21Foo, U8) => (UA21Foo, 1)
  fun nested(): ((UA21Foo, U8), U8) => ((UA21Foo, 2), 3)
  fun partial(): (UA21Foo, U8) => (UA21Foo, 4)
  fun both_partial(): (UA21Foo, U8) ? => if false then error end; (UA21Foo, 13)
  fun any(): (UA21Foo, U8) => (UA21Foo, 11)
  fun none(): (UA21Foo, U8) => (UA21Foo, 14)

class val UA21D is (UA21B & UA21C)
  let _bool: Bool

  new val create(bool: Bool) => _bool = bool

  fun one(): ((U16, U8) | (Bool, U8)) =>
    if _bool then (true, 5) else (U16(777), 6) end

  fun nested(): (((U16, U8) | (Bool, U8)), U8) =>
    if _bool then ((true, 7), 8) else ((U16(777), 9), 10) end

  fun partial(): ((U16, U8) | (Bool, U8)) => one()

  fun both_partial(): ((U16, U8) | (Bool, U8)) ? =>
    if _bool then (true, 15) else error end

  fun any(): ((UA21Foo, F32) | (UA21Foo, U8)) =>
    if _bool then (UA21Foo, F32(2.5)) else (UA21Foo, U8(12)) end

  fun none(): ((UA21Foo, F32) | (UA21Foo, F64)) =>
    if _bool then (UA21Foo, F32(3.5)) else (UA21Foo, F64(4.5)) end

  fun val print(out: _SyncOut) => UA21Print(this, out)

primitive UA21Print
  fun _label(): String => "tuple-results-of-two-traits"
  fun apply(c: UA21C, out: _SyncOut) =>
    (let a, let b) = c.one()
    out.push(UA21Print._label(), a.string() + " " + b.string())
    ((let d, let e), let f) = c.nested()
    out.push(
      UA21Print._label(),
      d.string() + " " + e.string() + " " + f.string())

    try
      (let g, let h) = c.partial()?
      out.push(UA21Print._label(), g.string() + " " + h.string())
    end

    try
      (let g, let h) = c.both_partial()?
      out.push(UA21Print._label(), g.string() + " " + h.string())
    else
      out.push(UA21Print._label(), "error")
    end

    match c.any()
    | (_, let i: F32) => out.push(UA21Print._label(), "F32 " + i.string())
    | (_, let i: U8) => out.push(UA21Print._label(), "U8 " + i.string())
    end

    match c.none()
    | (_, let i: F32) => out.push(UA21Print._label(), "F32 " + i.string())
    | (_, let i: F64) => out.push(UA21Print._label(), "F64 " + i.string())
    end

// Do not reorder: keep calls in UA21Run in order to preserve reach order.
primitive UA21Run
  fun apply(out: _SyncOut) =>
    first(UA21Both, out)
    second(out)

  fun first(x: (UA21P & UA21B), out: _SyncOut) =>
    out.push(UA21Print._label(), x.one()._2.string())
    out.push(UA21Print._label(), x.nested()._2.string())
    try out.push(UA21Print._label(), x.partial()?._2.string()) end
    try out.push(UA21Print._label(),
      x.both_partial()?._2.string()) end
    out.push(UA21Print._label(), x.any()._2.string())
    out.push(UA21Print._label(), x.none()._2.string())

  fun second(out: _SyncOut) =>
    UA21D(true).print(out)
    UA21D(false).print(out)

class val UA22Wrap[A: #any*]

trait UA22Text[A: #any*]
  fun text(): String

class UA22Page[A: #any*] is UA22Text[A]
  let _text: String = "class"
  fun text(): String => _text

type UA22Moved is String iso^

trait UA22Text2[A: #any*]
  fun text(): String

class UA22Page2[A] is UA22Text2[A]
  let _text: String = "trait"
  fun text(): String => _text

trait UA22Text3[A: #any*]
  fun text(): String

class UA22Page3[A] is UA22Text3[A]
  let _text: String = "union"
  fun text(): String => _text

class UA22Blank
  let _count: U64 = 3
  fun text(): String => "blank"

trait UA22Text4[A: #any*]
  fun text(): String

class UA22Page4[A] is UA22Text4[A]
  let _text: String = "parameter"
  fun text(): String => _text

class UA22Reader[A: Any #any*]
  fun read(text: UA22Text4[A]): String => text.text()

trait UA22Text5[A: #any*]
  fun text(): String

class UA22Page5 is UA22Text5[String iso^]
  let _text: String = "provided"
  fun text(): String => _text

interface val UA22HasWrap[A: #any*]
  fun wrap_ua22(): (UA22Wrap[A] | None)
  fun name_ua22(): String

class val UA22Wrong[A: #any*]
  fun wrap_ua22(): (UA22Wrap[A] | None) => None
  fun name_ua22(): String => "wrong"

class val UA22Right[A: #any*]
  fun wrap_ua22(): (UA22Wrap[A] | None) => None
  fun name_ua22(): String => "right"
  fun hop(): String => "hop"

type UA22Inner is ((UA22Wrap[String iso], U8) | (String, String))

trait val UA22Nested
  fun result(): ((Any val, Any val), (U8 | U16))
  fun param(p: ((UA22Inner, U8) | (UA22Inner, U16))): String

class val UA22NestedC is UA22Nested
  fun result(): ((UA22Inner, U8) | (UA22Inner, U16)) =>
    let x: UA22Inner = (UA22Wrap[String iso], 1)
    (x, U8(7))

  fun param(p: ((Any val, Any val), (U8 | U16))): String =>
    UA22Second(p._1)

primitive UA22Second
  fun apply(p: (Any val, Any val)): String =>
    match p._2
    | let s: String => s
    | let n: U8 => n.string()
    else
      "wrong"
    end

primitive UA22Pair[A]
  fun apply(): (UA22Wrap[A^], U8) => (UA22Wrap[A^], 9)

primitive UA22P1
primitive UA22P2
primitive UA22P3

interface UA22Steps[A: #any*]
  fun step_ua22(): UA22Steps[A]
  fun count_ua22(): U32
  fun wrap_ua22(): (UA22Wrap[A] | None)

interface UA22Pairs[A, B]
  fun step_ua22(): UA22Pairs[B, A]
  fun count_ua22(): U32

class UA22Cycle[A, B, C, D]
  let _count: U32
  new create(count': U32) => _count = count'
  fun step_ua22(): UA22Cycle[B, C, A, D] => UA22Cycle[B, C, A, D](_count + 1)
  fun count_ua22(): U32 => _count
  fun wrap_ua22(): (UA22Wrap[D] | None) => None

// Do not reorder or remove fields: keep UA22Main fields and calls in order
// to preserve reach order.
class UA22Main
  let _steps: (UA22Steps[String iso^] | None) = None
  let _page: (UA22Page[String iso^] | None) = None
  let _text2: (UA22Text2[UA22Moved] | None) = None
  let _text3: (UA22Text3[String iso^] | UA22Blank) = UA22Blank
  let _reader: (UA22Reader[String iso^] | None) = None
  let _text5: (UA22Text5[String iso] | None) = None

  new create(out: _SyncOut) =>
    out.push(_label(), _text3.text())
    out.push(_label(), UA22Pair[String iso]()._2.string())
    first(UA22Right[String iso])
    let w: UA22HasWrap[String iso^] = UA22Wrong[String iso^]
    texts(out)
    union(out, UA22Page3[String iso])
    out.push(_label(), second())
    nested(out)
    let steps: UA22Steps[String iso] =
      UA22Cycle[UA22P1, UA22P2, UA22P3, String iso](7)
    let pairs: UA22Pairs[UA22P1, UA22P2] = steps
    out.push(_label(), pairs.count_ua22().string())

  fun _label(): String => "types-differing-in-ephemerality-behind-a-trait"

  fun texts(out: _SyncOut) =>
    let t: UA22Text[String iso] = UA22Page[String iso]
    out.push(_label(), t.text())
    let t2: UA22Text2[String iso] = UA22Page2[String iso]
    out.push(_label(), t2.text())
    out.push(_label(),
      UA22Reader[String iso].read(UA22Page4[String iso]))
    let t5: UA22Text5[String iso^] = UA22Page5
    out.push(_label(), t5.text())

  fun union(out: _SyncOut, t: (UA22Text3[String iso] | UA22Blank)) =>
    out.push(_label(), t.text())

  fun first(x: UA22Right[String iso]): String => x.hop()

  fun second(): String =>
    let r: UA22HasWrap[String iso^] = UA22Right[String iso^]
    r.name_ua22()

  fun nested(out: _SyncOut) =>
    let n: UA22Nested = UA22NestedC
    out.push(_label(),
      UA22Second(n.result()._1))
    let x: UA22Inner = (UA22Wrap[String iso], 2)
    out.push(_label(),
      n.param((x, U8(7))))

primitive UA22Run
  fun apply(out: _SyncOut) =>
    UA22Main(out)

class val UA23W[A: Any #any*]

trait val UA23Result
  fun f(): (Any val, Any val)

class val UA23ResultC is UA23Result
  fun f(): ((UA23W[String iso], U8) | (String, String)) =>
    (UA23W[String iso], 1)

primitive UA23Pair[A: Any #any]
  fun apply(): (UA23W[A^], U8) => (UA23W[A^], 9)

trait val UA23Param
  fun f(p: ((UA23W[String iso^], U16) | (UA23W[String iso^], String))): String

class val UA23ParamC is UA23Param
  fun f(p: (UA23W[String iso^], (U16 | String))): String =>
    match p._2
    | let n: U16 => n.string()
    | let s: String => s
    end

primitive UA23Take
  fun apply(): (UA23W[String iso], U16) => (UA23W[String iso], 8)

primitive UA23Run
  fun _label(): String => "types-differing-in-ephemerality-in-a-boxed-tuple"
  fun apply(out: _SyncOut) =>
    out.push(_label(), UA23Pair[String iso]()._2.string())
    out.push(_label(), UA23Take()._2.string())
    result(out)
    param(out)

  fun result(out: _SyncOut) =>
    let t: UA23Result = UA23ResultC

    match t.f()._2
    | let s: String =>
      out.push(_label(), "string " +
        s)
    | let n: U8 =>
      out.push(_label(), n.string())
    else
      out.push(_label(), "wrong")
    end

  fun param(out: _SyncOut) =>
    let t: UA23Param = UA23ParamC
    out.push(_label(),
      t.f((UA23W[String iso^], 2)))
    out.push(_label(),
      t.f((UA23W[String iso^], "s")))

type UA24OrTag[A] is (A | U8 tag)
type UA24OpaqueWord is UA24OrTag[U8 tag]

primitive UA24Generic
  fun apply[A: Any #read](value: U8 box): U8 =>
    match value
    | let n: (A | U8 box) => 1
    end

primitive UA24Unconstrained
  fun apply[A](value: A): Bool =>
    match value
    | let n: U8 box => true
    else false
    end

trait UA24Wide[A]
  fun number(): (A | None)

trait UA24Narrow[A]
  fun number(): A

class UA24Both is (UA24Wide[UA24OpaqueWord] & UA24Narrow[UA24OpaqueWord])
  fun number(): UA24OpaqueWord => U8(5)

primitive UA24Combined
  fun apply[A](both: (UA24Wide[A] & UA24Narrow[A])): Bool =>
    match both.number()
    | let n: U8 box => true
    else false
    end

class UA24C

primitive UA24Run
  fun apply(out: _SyncOut) =>
    let case_label = "union-of-one-machine-word-in-match"
    let word: U8 = 5
    let any: Any val = word
    let either: (U8 val | U8 ref) = word

    let from_word =
      match word
      | let n: (U8 ref | U8 val) => n.u32()
      end
    let from_union =
      match either
      | let n: (U8 ref | U8 val) => n.u32()
      end
    let from_any =
      match any
      | let n: (U8 ref | U8 val) => n.u32()
      else 0
      end
    let from_tuple =
      match (any, word)
      | (let n: (U8 ref | U8 val), let m: U8) => n.u32()
      else 0
      end
    let from_as = try (any as (U8 ref | U8 val)).u32() else 0 end

    let instance: (UA24C ref | U8 ref) = UA24C
    let from_object =
      match instance
      | let a: Any ref => true
      end
    let unique: (UA24C iso | U8 iso) = recover iso UA24C end
    let from_unique =
      match consume unique
      | let a: Any iso => true
      end

    let receiver: (U8 ref | U8 val) = word

    if (from_word == 5) and (from_union == 5) and (from_any == 5) and
      (from_tuple == 5) and (from_as == 5) and (UA24Generic[U8](5) == 1) and
      from_object and from_unique and not UA24Unconstrained[U8 tag](5) and
      not UA24Combined[UA24OpaqueWord](UA24Both) and
      (receiver.string() == "5")
    then
      out.exit(case_label, 1)
    end

type UA25OrBox[A: Any #read] is (A | U64 box)
type UA25Mixed is UA25OrBox[U64]

class UA25Holder
  let array: Array[UA25Mixed] = Array[UA25Mixed]
  var field: UA25Mixed = 0

  fun ref put(value: U64) =>
    array.push(value)
    field = value

  fun whole(): this->Array[UA25Mixed] => array

  fun first(): this->UA25Mixed ? => array(0)?

  fun last(): this->UA25Mixed => field

primitive UA25Copy
  fun apply[A: Any #share](value: A): Array[A!] =>
    let array = Array[A!]
    array.push(value)
    array

type UA25Aliased[A: Any #any] is A!

class UA25Item
  let value: U64

  new create() => value = 10
  new other() => value = 11

interface UA25Source
  fun word_ua25(): UA25Aliased[this->U64]
  fun pair_ua25(): UA25Aliased[this->(String, U64)]
  fun item_ua25(): UA25Aliased[this->UA25Item ref]

class UA25Values
  let _item: UA25Item = UA25Item.other()

  fun word_ua25(): UA25Aliased[this->U64] => 8
  fun pair_ua25(): UA25Aliased[this->(String, U64)] => ("nine", 9)
  fun item_ua25(): UA25Aliased[this->UA25Item ref] => _item

primitive UA25Read
  fun apply[A: UA25Source #read](source: A): Bool =>
    let words = [source.word_ua25()]
    let pairs = [source.pair_ua25()]
    (let name, let number) = source.pair_ua25()

    try
      ((words(0)? + 1) == 9) and (pairs(0)?._1 == "nine") and
        (pairs(0)?._2 == 9) and (name == "nine") and (number == 9) and
        (source.word_ua25() is source.word_ua25()) and
          (source.item_ua25().value == 11) and
        (source.item_ua25().create().value == 10)
    else
      false
    end

primitive UA25Is
  fun apply(value: Any box, expected: U64): Bool =>
    match value
    | let n: U64 box => n == expected
    else false
    end

primitive UA25Run
  fun apply(out: _SyncOut) =>
    let case_label = "union-of-one-machine-word-through-a-viewpoint"
    let holder: UA25Holder val =
      recover val
        let h: UA25Holder ref = UA25Holder
        h.put(5)
        h.put(6)
        h
      end
    let clone = holder.array.clone()
    let readable: Array[UA25Mixed] box = holder.array
    let clone_of_readable = readable.clone()
    let slice = holder.array.slice(1)
    let copy: Array[U64] = UA25Copy[(U64 | U64)](7)

    try
      if UA25Is(holder.first()?, 5) and UA25Is(holder.last(), 6) and
        UA25Is(holder.whole()(1)?, 6) and UA25Is(clone(0)?, 5) and
          UA25Is(clone(1)?, 6) and
        UA25Is(clone_of_readable(1)?, 6) and UA25Is(slice(0)?, 6) and
        (copy(0)? == 7) and
        UA25Read[(UA25Source ref & Any ref)](UA25Values) and
        UA25Read[UA25Source val](UA25Values)
      then
        out.exit(case_label, 1)
      end
    end

interface val UA26I1
  fun f_ua26(): U8
interface val UA26I2
  fun f_ua26(): U8
  fun g_ua26(): U8
class val UA26One is UA26I1
  let n: U8
  new val create(n': U8) => n = n'
  fun f_ua26(): U8 => n
class val UA26Two is UA26I2
  let n: U8
  new val create(n': U8) => n = n'
  fun f_ua26(): U8 => n
  fun g_ua26(): U8 => n + 100

type UA26T is ((UA26I2, U32) | (UA26I1, U32))
type UA26G[A: Any #any, B: Any #any] is ((A, U32) | (B, U32))
type UA26Nested is (((UA26I2, U32) | (UA26I1, U32)), U8)
type UA26Three is ((UA26I2, U8, U64) | (UA26I1, U8, U64) | (UA26Two, U8, U64))
type UA26WithAny is ((U8, U32) | (Any val, U32))
type UA26Wide is ((U8, (U16 | None)) | ((U8 | None), (U16 | None)))
type UA26Ptr is ((UA26One, U32) | (UA26Two, U32))
type UA26PI1 is (UA26I1, U32)
type UA26PI2 is (UA26I2, U32)
type UA26POne is (UA26One, U32)
type UA26PTwo is (UA26Two, U32)
type UA26OrNone is ((UA26I2, U32) | (UA26I1, U32) | None)

class UA26Cell[A: Any val]
  var a: A
  new create(a': A) => a = a'
  fun get(): A => a
  fun ref set(a': A): A^ => a = a'

trait UA26Src
  fun one(): (UA26I1, U32)
  fun two(x: (UA26I1, U32)): U32
class UA26Impl is UA26Src
  new create() => None
  fun one(): UA26G[UA26I2, UA26I1] => (UA26Two(9), 10)
  fun two(x: UA26G[UA26I2, UA26I1]): U32 =>
    match x | (let i: UA26I1, let n: U32) => n + i.f_ua26().u32() end

primitive UA26P
  fun show(t: UA26T): String =>
    match t
    | (let i: UA26I2, let n: U32) =>
      "two " + i.g_ua26().string() + "," + n.string()
    | (let i: UA26I1, let n: U32) =>
      "one " + i.f_ua26().string() + "," + n.string()
    end
  fun whole[A: Any val](t: A): String =>
    match t
    | let p: UA26PI2 => "I2 " + p._1.g_ua26().string() + "," + p._2.string()
    | let p: UA26PI1 => "I1 " + p._1.f_ua26().string() + "," + p._2.string()
    else "else"
    end
  fun cast(t: UA26T): String =>
    try (t as (UA26Two, U32))._2.string() else "error" end
  fun any(t: UA26WithAny): String =>
    match t
    | (let a: U8, let n: U32) => "U8 " + a.string() + "," + n.string()
    | (let s: String, let n: U32) => s + "," + n.string()
    else "else"
    end
  fun wide(t: UA26Wide): String =>
    match t
    | (let a: U8, let b: U16) => a.string() + "," + b.string()
    | (let a: U8, None) => a.string() + ",None"
    | (None, let b: U16) => "None," + b.string()
    else "None,None"
    end
  fun ptr(t: UA26Ptr): String =>
    match t
    | let p: UA26POne => "One " + p._2.string()
    | let p: UA26PTwo => "Two " + p._2.string()
    end
  fun orn(t: UA26OrNone): String =>
    match t
    | None => "None"
    | (let i: UA26I2, let n: U32) => "two " + n.string()
    | (let i: UA26I1, let n: U32) => "one " + n.string()
    end
  fun id[X: Any val](x: X): X => x

primitive UA26Run
  fun apply(out: _SyncOut) =>
    let case_label = "union-of-tuples-stored-in-place"
    let a: Array[UA26T] = Array[UA26T]
    a.push((UA26One(1), 2))
    let b: Array[(UA26I1, U32)] = a
    b.push((UA26Two(3), 4))
    try b(0)? = (UA26Two(5), 6) end
    for t in a.values() do out.push(case_label, UA26P.show(t)) end
    for t in b.clone().values() do
      out.push(case_label, t._1.f_ua26().string() + "," + t._2.string())
    end
    let c: Array[(UA26I1, U32)] = [(UA26One(7), 8)]
    let d: Array[UA26T] = c
    d.push((UA26Two(1), 1))
    try
      out.push(case_label, UA26P.show(d.pop()?) + " " + d.size().string() + " "
        + c.size().string())
    end
    let e: UA26Cell[(UA26I1, U32)] =
      UA26Cell[UA26G[UA26I2, UA26I1]]((UA26Two(1), 2))
    out.push(case_label, e.get()._2.string())
    e.set((UA26One(2), 3))
    out.push(case_label, e.get()._1.f_ua26().string() + "," +
      e.get()._2.string())
    out.push(case_label, UA26P.show(UA26P.id[UA26T]((UA26One(4), 5))) + " "
      + UA26P.show(UA26P.id[(UA26I1, U32)]((UA26Two(4), 5))))
    out.push(case_label, UA26P.whole[UA26T]((UA26Two(1), 2)) + " " +
      UA26P.whole[UA26T]((UA26One(1), 2)) + " "
      + UA26P.whole[(UA26I1, U32)]((UA26Two(1), 2)))
    out.push(case_label, UA26P.cast((UA26Two(1), 2)) + " " +
      UA26P.cast((UA26One(1), 2)))
    let n: Array[UA26Nested] = [((UA26Two(1), 2), 3)]
    let n': Array[((UA26I1, U32), U8)] = n
    n'.push(((UA26One(4), 5), 6))
    for ((i, u), w) in n'.values() do
      out.push(case_label, i.f_ua26().string() + "," + u.string() + "," +
        w.string())
    end
    let th: Array[UA26Three] = [(UA26One(1), 2, 3); (UA26Two(4), 5, 6)]
    let th': Array[(UA26I1, U8, U64)] = th
    for (i, u, w) in th'.values() do
      out.push(case_label, i.f_ua26().string() + "," + u.string() + "," +
        w.string())
    end
    let an: Array[UA26WithAny] = [(U8(1), 2); ("s", 3)]
    let an': Array[(Any val, U32)] = an
    an'.push((U8(4), 5)); an'.push((None, 6))
    for x in an.values() do out.push(case_label, UA26P.any(x)) end
    let wi: Array[UA26Wide] = [(1, 2); (3, None); (None, 4); (None, None)]
    let wi': Array[((U8 | None), (U16 | None))] = wi
    wi'.push((5, 6))
    for x in wi.values() do out.push(case_label, UA26P.wide(x)) end
    out.push(case_label, UA26P.ptr((UA26One(1), 2)) + " " +
      UA26P.ptr((UA26Two(3), 4)))
    out.push(case_label, UA26P.orn(None) + " " + UA26P.orn((UA26One(1), 2)) +
      " " + UA26P.orn((UA26Two(3), 4)))
    let s: UA26Src = UA26Impl
    out.push(case_label, s.one()._2.string() + " " +
      s.two((UA26One(5), 6)).string())
    let l = {(t: UA26T): UA26T => t}
    let l': {((UA26I1, U32)): (UA26I1, U32)} val = l
    out.push(case_label, l'((UA26Two(3), 4))._2.string())
    let cap: UA26T = (UA26One(8), 9)
    out.push(case_label, {()(cap): String => UA26P.show(cap) }())
    let x1: UA26One = UA26One(1)
    let t1: UA26T = (x1, 2)
    let t2: (UA26I1, U32) = t1
    out.push(case_label, (t1 is t2).string() + " " +
      (t1 is (x1, U32(2))).string() + " "
      + (t1 is (x1, U32(3))).string() + " "
      + (digestof t1 == digestof t2).string())

interface val UA27I1
  fun f_ua27(): U8
interface val UA27I2
  fun f_ua27(): U8
  fun g_ua27(): U8

class val UA27One is UA27I1
  new val create() => None
  fun f_ua27(): U8 => 1

class val UA27Two is (UA27I1 & UA27I2)
  new val create() => None
  fun f_ua27(): U8 => 2
  fun g_ua27(): U8 => 3

type UA27Pair[A: Any #any, B: Any #any] is ((A, U32) | (B, U32))
type UA27Nested is UA27Pair[(UA27I2, U16), (UA27I1, U16)]
type UA27Deeper is UA27Pair[((UA27I2, U16), U8), ((UA27I1, U16), U8)]
type UA27Three[A: Any #any, B: Any #any, C: Any #any] is
  ((A, U32) | (B, U32) | (C, U32))

primitive UA27Run
  fun apply(out: _SyncOut) =>
    let case_label = "union-of-tuples-stored-in-place-nested"
    let a: Array[((UA27I1, U16), U32)] = a.create()
    let b: Array[UA27Nested] = a
    b.push(((UA27Two, 3), 4))
    a.push(((UA27One, 5), 6))
    for ((i, n), m) in a.values() do
      out.push(case_label, i.f_ua27().string() + "," + n.string() + "," +
        m.string())
    end
    for t in b.values() do
      match t
      | ((let i: UA27I2, let n: U16), let m: U32) =>
        out.push(
          case_label,
          "I2 " + i.g_ua27().string() + "," + n.string() + "," + m.string())
      | ((let i: UA27I1, let n: U16), let m: U32) =>
        out.push(case_label, "I1 " + n.string() + "," + m.string())
      end
    end

    let c: Array[(((UA27I1, U16), U8), U32)] = c.create()
    let d: Array[UA27Deeper] = c
    d.push((((UA27Two, 7), 8), 9))
    try
      ((_, let n: U16), let m: U8) = c(0)?._1
      out.push(case_label, n.string() + "," + m.string() + "," +
        c(0)?._2.string())
    end

    let e: Array[(Any val, U32)] = e.create()
    let f: Array[UA27Three[UA27I2, UA27I1, Any val]] = e
    let g: Array[UA27Three[UA27I2, Any val, UA27I1]] = e
    f.push((UA27Two, 10))
    g.push((None, 11))
    f.push((U8(12), 13))
    for (x, n) in e.values() do
      match x
      | let i: UA27I2 => out.push(case_label, "I2 " + n.string())
      | let u: U8 => out.push(case_label, "U8 " + u.string() + "," + n.string())
      | None => out.push(case_label, "None " + n.string())
      end
    end

interface val UA28I1
  fun f_ua28(a: U8): U8

interface val UA28I2
  fun f_ua28(b: U8): U8

primitive UA28P is (UA28I1 & UA28I2)
  fun f_ua28(x: U8): U8 => x

primitive UA28Push
  fun apply[X: Any val](a: Array[(X | (UA28I1, U32))], x: X) =>
    a.push(x)

class UA28C

type UA28Both[A, B] is ((A, U64) | (B, U64))

primitive UA28Sum
  fun apply(xs: Array[(U64, U64)]): U64 =>
    var sum: U64 = 0
    for (x, _) in xs.values() do sum = sum + x end
    sum

primitive UA28Run
  fun apply(out: _SyncOut) =>
    let case_label = "union-of-tuples-stored-in-place-viewpoint"
    let a = Array[(UA28I1, U32)]
    UA28Push[(UA28I2, U32)](a, (UA28P, 77))
    try out.push(case_label, a(0)?._2.string()) end

    let b: Array[((U64, UA28C ref) | (U64, UA28C val))] val =
      recover val
        let r = Array[((U64, UA28C ref) | (U64, UA28C val))]
        r.push((U64(5), recover val UA28C end))
        r
      end
    try
      match b.clone()(0)?
      | (let n: U64, _) => out.push(case_label, n.string())
      end
    end

    let c: Array[((Any ref, U8) | (U8, U8))] val =
      recover val
        let r = Array[((Any ref, U8) | (U8, U8))]
        r.push((U8(1), U8(2)))
        r
      end
    try
      match c(0)?
      | (let x: U8, let y: U8) => out.push(case_label, x.string() + y.string())
      end
    end

    let d = Array[((U8 | None), U8)]
    let e: Array[(((U8 | None), U8) | ((None | U8), U8))] = d
    e.push((None, 6))
    try out.push(case_label, d(0)?._2.string()) end

    let f: Array[UA28Both[U64, U64 box]] val =
      recover val [as UA28Both[U64, U64 box]: (5, 1); (6, 1)] end
    out.push(case_label, UA28Sum(f.slice()).string())

    let g: Array[UA28Both[UA28C ref, UA28C box]] = [(UA28C, 5)]
    let g': Array[UA28Both[UA28C ref, UA28C box]] box = g
    let h: Array[(UA28C box, U64)] = g'.slice()
    try out.push(case_label, h(0)?._2.string()) end

class val UA29One
  new val create() => None

class val UA29Two
  new val create() => None

class UA29Box[A: Any val]
  let a: A
  new create(a': A) => a = a'

type UA29Members is ((UA29One, U32) | (UA29Two, U32))
type UA29Elements is ((UA29One | UA29Two), U32)

type UA29Wide is ((UA29One, U32) | (Any val, U32))

type UA29Narrow is ((UA29One, U32) | ((UA29One | UA29Two), U32))

primitive UA29Which
  fun apply(x: Any box): String =>
    let members =
      match x
      | let b: UA29Box[UA29Members] box => "Members "
      else ""
      end
    let elements =
      match x
      | let b: UA29Box[UA29Elements] box => "Elements "
      else ""
      end
    let wide =
      match x
      | let b: UA29Box[UA29Wide] box => "Wide "
      else ""
      end
    let narrow =
      match x
      | let b: UA29Box[UA29Narrow] box => "Narrow "
      else ""
      end
    let any =
      match x
      | let b: UA29Box[(Any val, U32)] box => "Any "
      else ""
      end
    let one =
      match x
      | let b: UA29Box[(UA29One, U32)] box => "One "
      else ""
      end
    let size =
      match x
      | let b: UA29Box[(UA29One, U32, U32)] box => "Size "
      else ""
      end
    members + elements + wide + narrow + any + one + size + "."

primitive UA29Run
  fun apply(out: _SyncOut) =>
    let case_label = "union-of-tuples-types-kept-apart-in-a-match"
    out.push(case_label, UA29Which(UA29Box[UA29Members]((UA29One, 1))))
    out.push(case_label, UA29Which(UA29Box[UA29Elements]((UA29One, 1))))
    out.push(case_label, UA29Which(UA29Box[UA29Wide]((UA29One, 1))))
    out.push(case_label, UA29Which(UA29Box[UA29Narrow]((UA29One, 1))))
    out.push(case_label, UA29Which(UA29Box[(Any val, U32)]((UA29One, 1))))
    out.push(case_label, UA29Which(UA29Box[(UA29One, U32)]((UA29One, 1))))
    out.push(case_label,
      UA29Which(UA29Box[(UA29One, U32, U32)]((UA29One, 1, 1))))
