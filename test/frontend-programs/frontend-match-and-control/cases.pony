class MC01C
  new iso create() => None
  new iso create_with[T](n: U8) => None

class MC01Holder
  var f: MC01C iso = recover MC01C end

  fun ref reset() =>
    f = (consume f; f.create())
    f = (consume f; this.f.create_with[U8](1))

actor MC01A
  new create() => None

class MC01ActorHolder
  var a: MC01A = MC01A

  fun ref reset() =>
    a = (consume a; a.create())

primitive MC01Run
  fun apply(out: _SyncOut) =>
    MC01Holder.reset()
    MC01ActorHolder.reset()
    let fn = {ref ()(x: MC01C iso = recover MC01C end) => x = (consume x; x.create())}
    fn()
    out.push("consumed-field-constructor-shorthand", "ok")

primitive MC02Run
  fun apply(out: _SyncOut) =>
    let a = [as U32: 1; 2; 3]
    let b = [as U32: 10; 20; 30]

    var count: U32 = 0
    var sum_x: U32 = 0
    var sum_y: U32 = 0
    for (x, y) in (a.values(), b.values()) do
      count = count + 1
      sum_x = sum_x + x
      sum_y = sum_y + y
    end
    if (count != 3) or (sum_x != 6) or (sum_y != 60) then
      out.exit("for-multi-iterator", 1)
      return
    end

    count = 0
    for xy in (a.values(), b.values()) do
      count = count + 1
    end
    if count != 3 then
      out.exit("for-multi-iterator", 1)
      return
    end

    let c = [as String: "a"; "b"; "c"]
    count = 0
    for (x, y, z) in (a.values(), b.values(), c.values()) do
      count = count + 1
    end
    if count != 3 then
      out.exit("for-multi-iterator", 1)
      return
    end

    let short = [as U32: 100]
    count = 0
    for (x, y) in (a.values(), short.values()) do
      count = count + 1
    end
    if count != 1 then
      out.exit("for-multi-iterator", 1)
      return
    end

    let empty = Array[U32]
    var else_fired: Bool = false
    for (x, y) in (empty.values(), a.values()) do
      out.exit("for-multi-iterator", 1)
      return
    else
      else_fired = true
    end
    if not else_fired then
      out.exit("for-multi-iterator", 1)
      return
    end
    out.push("for-multi-iterator", "ok")

class MC03C1 fun one(): I32 => 1
class MC03C2 fun two(): I32 => 2
class MC03C3 fun three(): I32 => 3

primitive MC03Foo
  fun apply(c': (MC03C1 | MC03C2 | MC03C3)): I32 =>
    match \exhaustive\ c'
    | let c: MC03C1 => c.one()
    | let c: MC03C2 => c.two()
    | let c: MC03C3 => c.three()
    end

primitive MC03Run
  fun apply(out: _SyncOut) =>
    out.exit("match-exhaustive-all-cases-of-union", MC03Foo(MC03C3))

primitive MC04P1 fun one(): I32 => 1
primitive MC04P2 fun two(): I32 => 2
primitive MC04P3 fun three(): I32 => 3

primitive MC04Foo
  fun apply(p': (MC04P1 | MC04P2 | MC04P3)): I32 =>
    match \exhaustive\ p'
    | let p: MC04P1 => p.one()
    | let p: MC04P2 => p.two()
    | let p: MC04P3 => p.three()
    end

primitive MC04Run
  fun apply(out: _SyncOut) =>
    out.exit("match-exhaustive-all-cases-primitive-values", MC04Foo(MC04P3))

trait MC05T[X]
interface MC05I[X]
  fun get_mc05(): X

class MC05Box[X: Any val] is MC05T[X]
  let _x: X
  new create(x: X) => _x = x
  fun get_mc05(): X => _x

primitive MC05P
  fun f[A: Any val](x: (MC05T[U8] | None)): String =>
    match x
    | let y: MC05Box[A] => "matched"
    else
      "no match"
    end

  fun g[A: Any val](x: (MC05I[U8] | None)): String =>
    match x
    | let y: MC05Box[A] => "matched"
    else
      "no match"
    end

primitive MC05Run
  fun apply(out: _SyncOut) =>
    out.push("match-generic-class-against-trait-operand", MC05P.f[U8](MC05Box[U8](1)))
    out.push("match-generic-class-against-trait-operand", MC05P.g[U8](MC05Box[U8](1)))

class MC06Wrap[X]
class MC06Box[X]

primitive MC06P
  fun f[X: Any val, Y: Any val, A: MC06Wrap[X], B: MC06Wrap[Y]](x: (MC06Box[A] | None))
    : String
  =>
    match x
    | let y: MC06Box[B] => "matched"
    else
      "no match"
    end

  fun g[X: Any val, Y: Any val, A: MC06Wrap[X], B: MC06Wrap[Y]](x: (MC06Box[A] | None))
    : String
  =>
    try
      x as MC06Box[B]
      "as matched"
    else
      "as failed"
    end

primitive MC06Run
  fun apply(out: _SyncOut) =>
    out.push("match-same-class-constraints", MC06P.f[U8, U8, MC06Wrap[U8], MC06Wrap[U8]](MC06Box[MC06Wrap[U8]]))
    out.push("match-same-class-constraints", MC06P.g[U8, U8, MC06Wrap[U8], MC06Wrap[U8]](MC06Box[MC06Wrap[U8]]))

class MC07C

struct MC07S[A: #any*]
  var x: U64 = 7

type MC07Tagged is (MC07S[MC07C iso] tag, U8)
type MC07Eph is MC07C iso^

primitive MC07Run
  fun apply(out: _SyncOut) =>
    f((MC07S[MC07C iso], 1))
    g((MC07S[MC07C iso], 1))
    out.push("match-struct-type-args-differing-in-ephemerality", "ok")

  fun f(x: (MC07Tagged | (MC07S[MC07C iso^] ref, U8))) =>
    match x
    | (let s: MC07S[MC07C iso^] ref, let n: U8) => s.x = 9
    end

  fun g(x: (MC07Tagged | (MC07S[MC07Eph] ref, U8))) =>
    match x
    | (let s: MC07S[MC07Eph] ref, let n: U8) => s.x = 9
    end

interface MC08Iter[T]
  fun next_mc08(): T ?

class MC08ItemIter[T] is MC08Iter[T]
  fun next_mc08(): T ? => error

interface MC08Reader[T]
  fun items_mc08(): MC08Iter[T]
  fun size_mc08(): USize

class MC08Items[T]
  let _size: USize
  new create(size': USize) => _size = size'
  fun items_mc08(): MC08ItemIter[T] => MC08ItemIter[T]
  fun size_mc08(): USize => _size

primitive MC08P
  fun f[A: Any val, B: Any val](x: (MC08Items[A] val | None)): String =>
    match x
    | let y: MC08Reader[B] val => "matched " + y.size_mc08().string()
    else
      "no match"
    end

primitive MC08Run
  fun apply(out: _SyncOut) =>
    out.push("match-structural-interface-with-type-params", MC08P.f[U8, U8](recover val MC08Items[U8](1) end))
    out.push("match-structural-interface-with-type-params", MC08P.f[U8, U8](None))

class \nosupertype\ MC09N

class MC09Box[T]
  new val create() => None

primitive MC09G
  fun m[X: Any val, A](b: MC09Box[X] val): Bool =>
    match b
    | let bb: MC09Box[(A, U32)] val => true
    else
      false
    end

  fun u[X: (Any val | MC09N val), A](b: MC09Box[X] val): Bool =>
    match b
    | let bb: MC09Box[(A, U32)] val => true
    else
      false
    end

primitive MC09Run
  fun apply(out: _SyncOut) =>
    let b: MC09Box[(U32, U32)] val = MC09Box[(U32, U32)]
    out.push("match-tuple-type-argument-with-type-parameter", MC09G.m[(U32, U32), U32](b).string())
    out.push("match-tuple-type-argument-with-type-parameter", MC09G.u[(U32, U32), U32](b).string())

type MC10Tree is (None | MC10List[MC10Tree])
type MC10Tree2 is MC10List[(None | MC10Tree2)]

class MC10List[T]

interface MC10WrapI[X]
  fun f_mc10(): X

interface MC10LoopI
  fun f_mc10(): MC10LoopI

class MC10Box[T]

primitive MC10P
  fun tree[A](b: MC10Box[A]): String =>
    match b
    | let x: MC10Box[(None | MC10List[A])] => "tree"
    else "else"
    end

  fun tree2[A](b: MC10Box[A]): String =>
    match b
    | let x: MC10Box[MC10List[(None | A)]] => "tree2"
    else "else"
    end

  fun iface[A](b: MC10Box[A]): String =>
    match b
    | let x: MC10Box[MC10WrapI[A]] => "iface"
    else "else"
    end

  fun arrow[A: String #read, B: String #read](b: MC10Box[A]): String =>
    match b
    | let x: MC10Box[A->String box] => "origin"
    | let y: MC10Box[B->A] => "rhs"
    else "else"
    end

primitive MC10Run
  fun apply(out: _SyncOut) =>
    out.push("match-type-arg-holding-type-param", MC10P.tree[MC10Tree](MC10Box[MC10Tree]))
    out.push("match-type-arg-holding-type-param", MC10P.tree2[MC10Tree2](MC10Box[MC10Tree2]))
    out.push("match-type-arg-holding-type-param", MC10P.iface[MC10LoopI](MC10Box[MC10LoopI]))
    out.push("match-type-arg-holding-type-param", MC10P.arrow[String val, String val](MC10Box[String val]))

interface MC11HasM
  fun m_mc11(): U32 ?

class MC11Bar[T]
  fun m_mc11(): T ? => error

class MC11Box[T]

primitive MC11Run
  fun apply(out: _SyncOut) =>
    test[MC11Bar[U32], U32](MC11Box[MC11Bar[U32]], out)

  fun test[X: MC11HasM, A](b: MC11Box[X], out: _SyncOut) =>
    match b
    | let x: MC11Box[MC11Bar[A]] => out.push("match-type-argument-holds-type-parameter-against-interface", "matched")
    else
      out.push("match-type-argument-holds-type-parameter-against-interface", "no match")
    end

trait MC12Tr[T]

class MC12Bar[T] is MC12Tr[T]

class MC12Box[T]

primitive MC12Run
  fun apply(out: _SyncOut) =>
    test[MC12Bar[U32], U32](MC12Box[MC12Bar[U32]], out)

  fun test[X: MC12Tr[U32], A](b: MC12Box[X], out: _SyncOut) =>
    match b
    | let x: MC12Box[MC12Bar[A]] => out.push("match-type-argument-holds-type-parameter-against-trait", "matched")
    else
      out.push("match-type-argument-holds-type-parameter-against-trait", "no match")
    end

trait MC13Get[A]
  fun get(): A^

interface MC13Named
  fun name_mc13(): String

class MC13C

class MC13Box[T]

primitive MC13Run
  fun apply(out: _SyncOut) =>
    test[MC13C](MC13Box[(MC13Get[MC13C] & MC13Named)], out)

  fun test[A](b: MC13Box[(MC13Get[MC13C] & MC13Named)], out: _SyncOut) =>
    match b
    | let x: MC13Box[(MC13Get[A] & MC13Named)] => out.push("match-type-argument-unconstrained-intersection-arm", "matched")
    else
      out.push("match-type-argument-unconstrained-intersection-arm", "no match")
    end

class MC14Bar[T]
class MC14Foo[P, Q, R]

primitive MC14Run
  fun apply(out: _SyncOut) =>
    test[U8, U8](MC14Foo[MC14Bar[U8], MC14Bar[U8], U8], out)

  fun test[A, B](b: MC14Foo[MC14Bar[B], MC14Bar[A], B], out: _SyncOut) =>
    match b
    | let x: MC14Foo[A, B, A] => out.push("match-type-arguments-cyclic-binding", "matched")
    else
      out.push("match-type-arguments-cyclic-binding", "no match")
    end

interface MC15Iter[T]
  fun next_mc15(): T ?

class MC15ItemIter[T] is MC15Iter[T]
  fun next_mc15(): T ? => error

interface MC15Reader[T]
  fun items_mc15(): MC15Iter[T]
  fun size_mc15(): USize

class MC15Items[T]
  let _size: USize
  new create(size': USize) => _size = size'
  fun items_mc15(): MC15ItemIter[T] => MC15ItemIter[T]
  fun size_mc15(): USize => _size

primitive MC15P
  fun f[A: Any val, B: Any val](x: (MC15Items[A] val | MC15Items[B] ref)): String =>
    match x
    | let y: MC15Reader[B] box => "matched " + y.size_mc15().string()
    else
      "no match"
    end

primitive MC15Run
  fun apply(out: _SyncOut) =>
    out.push("match-union-member-structural-interface-box-capture", MC15P.f[U8, U8](MC15Items[U8](2)))
    out.push("match-union-member-structural-interface-box-capture", MC15P.f[U8, U8](recover val MC15Items[U8](3) end))

class MC16Pair[X, Y]

trait MC16T
class MC16C is MC16T
class MC16Foo

primitive MC16P
  fun f[A: Any val, B: Any val](x: (MC16Pair[A, box->A] | None)): String =>
    match x
    | let y: MC16Pair[box->B, B] => "matched"
    else
      "no match"
    end

  fun trn_box[V: MC16Foo #read](w: V->MC16C trn): String =>
    match w
    | let y: MC16T box => "trn_box"
    end

  fun iftype_val[V: MC16Foo #read](w: V->MC16C box): String =>
    iftype V <: MC16Foo val then
      match w
      | let y: MC16T val => "iftype_val"
      end
    else
      "skipped"
    end

  fun iftype_union[V: MC16Foo #read](w: V->MC16C ref): String =>
    iftype V <: (MC16Foo ref | MC16Foo val) then
      match w
      | let y: (MC16T ref | MC16T val) => "iftype_union"
      end
    else
      "skipped"
    end

primitive MC16Run
  fun apply(out: _SyncOut) =>
    out.push("match-viewpoint-type-arg", MC16P.f[U8, U8](MC16Pair[U8, U8]))
    out.push("match-viewpoint-type-arg", MC16P.trn_box[MC16Foo ref](recover trn MC16C end))
    out.push("match-viewpoint-type-arg", MC16P.trn_box[MC16Foo val](recover val MC16C end))
    out.push("match-viewpoint-type-arg", MC16P.trn_box[MC16Foo box](MC16C))
    out.push("match-viewpoint-type-arg", MC16P.iftype_val[MC16Foo val](recover val MC16C end))
    out.push("match-viewpoint-type-arg", MC16P.iftype_val[MC16Foo box](MC16C))
    out.push("match-viewpoint-type-arg", MC16P.iftype_union[MC16Foo ref](MC16C))
    out.push("match-viewpoint-type-arg", MC16P.iftype_union[MC16Foo val](recover val MC16C end))

class MC17Box[A]

type MC17R is MC17Box[(MC17R | None)]
type MC17T is (MC17R, U8)

primitive MC17Run
  fun apply(out: _SyncOut) =>
    out.push("match-whole-tuple-recursive-alias-element", f((MC17Box[(MC17R | None)], 1)))
    out.push("match-whole-tuple-recursive-alias-element", f(None))

  fun f(x: (MC17T | None)): String =>
    match x
    | let t: MC17T => "matched"
    else
      "else"
    end

class MC18C
  let _out: _SyncOut

  new create(out: _SyncOut) =>
    _out = out
    _out.push("parenthesized-type-receiver", "create")

  new other(out: _SyncOut) =>
    _out = out
    _out.push("parenthesized-type-receiver", "other")

  fun ref apply(n: U8): U8 =>
    _out.push("parenthesized-type-receiver", "apply")
    n

primitive MC18P
  new create() => None
  fun apply(out: _SyncOut) => out.push("parenthesized-type-receiver", "P.apply")
  fun get(out: _SyncOut) => out.push("parenthesized-type-receiver", "P.get")

primitive MC18Run
  fun apply(out: _SyncOut) =>

    (MC18C).create(out)
    ((MC18C)).other(out)
    (MC18C)(out)
    (MC18C)(out)(1)
    let make = (MC18C)~create(out)
    out.push("parenthesized-type-receiver", "partial application")
    make()
    (MC18P).get(out)
    (MC18P)(out)

    (out.push("parenthesized-type-receiver", "sequence"); MC18C.other(out)).create(out)

interface val MC19I
  fun f_mc19(a: I32 = 1): I32

class val MC19C is MC19I
  new val create() => None
  fun f_mc19(a: I32 = 2): I32 => a

class MC19D[A: (MC19C val | MC19I val)]
  fun call_it(x: A): I32 => x.f_mc19()
  fun partially(x: A): I32 => let p = x~f_mc19(); p()

primitive MC19Run
  fun apply(out: _SyncOut) =>
    if (MC19D[MC19C].call_it(MC19C) == 2) and (MC19D[MC19I].call_it(MC19C) == 2) and
      (MC19D[MC19C].partially(MC19C) == 2) and (MC19D[MC19I].partially(MC19C) == 2)
    then
      out.exit("redundant-union-constraint-omits-remaining-members-argument", 1)
    end

trait MC20T1
  fun n(): I32

trait MC20T2

class val MC20One is MC20T1
  fun n(): I32 => 1

class val MC20Both is (MC20T1 & MC20T2)
  fun n(): I32 => 2

type MC20A0 is (MC20T1 val & MC20T2 val)
type MC20A1 is (MC20A0 & MC20A0)
type MC20A2 is (MC20A1 & MC20A1)
type MC20A3 is (MC20A2 & MC20A2)
type MC20A4 is (MC20A3 & MC20A3)
type MC20A5 is (MC20A4 & MC20A4)
type MC20A6 is (MC20A5 & MC20A5)
type MC20A7 is (MC20A6 & MC20A6)
type MC20A8 is (MC20A7 & MC20A7)
type MC20A9 is (MC20A8 & MC20A8)
type MC20A10 is (MC20A9 & MC20A9)
type MC20A11 is (MC20A10 & MC20A10)
type MC20A12 is (MC20A11 & MC20A11)
type MC20A13 is (MC20A12 & MC20A12)
type MC20A14 is (MC20A13 & MC20A13)
type MC20A15 is (MC20A14 & MC20A14)
type MC20A16 is (MC20A15 & MC20A15)
type MC20A17 is (MC20A16 & MC20A16)
type MC20A18 is (MC20A17 & MC20A17)
type MC20A19 is (MC20A18 & MC20A18)
type MC20A20 is (MC20A19 & MC20A19)
type MC20A21 is (MC20A20 & MC20A20)
type MC20A22 is (MC20A21 & MC20A21)
type MC20A23 is (MC20A22 & MC20A22)
type MC20A24 is (MC20A23 & MC20A23)
type MC20A25 is (MC20A24 & MC20A24)
type MC20A26 is (MC20A25 & MC20A25)
type MC20A27 is (MC20A26 & MC20A26)
type MC20A28 is (MC20A27 & MC20A27)
type MC20A29 is (MC20A28 & MC20A28)
type MC20A30 is (MC20A29 & MC20A29)
type MC20A31 is (MC20A30 & MC20A30)
type MC20A32 is (MC20A31 & MC20A31)
type MC20A33 is (MC20A32 & MC20A32)
type MC20A34 is (MC20A33 & MC20A33)
type MC20A35 is (MC20A34 & MC20A34)
type MC20A36 is (MC20A35 & MC20A35)
type MC20A37 is (MC20A36 & MC20A36)
type MC20A38 is (MC20A37 & MC20A37)
type MC20A39 is (MC20A38 & MC20A38)
type MC20A40 is (MC20A39 & MC20A39)

trait MC20Base
  fun f[A: MC20T1 val](x: A): I32 => x.n()
  fun f[A: MC20T1 val](x: A): I32 iftype A <: MC20A40 => x.n() * 10

class MC20C is MC20Base

primitive MC20Run
  fun apply(out: _SyncOut) =>
    let c = MC20C
    out.exit("repeated-aliases-in-inherited-guard", c.f[MC20One](MC20One) + c.f[MC20Both](MC20Both))

class MC21Runner
  var _s: (String | None)

  new create(out: _SyncOut) =>
    try
      _s = "".usize()?.string()
    else
      _s = None
    end
    out.push("try-else-can-initialize-fields", "ok")

primitive MC21Run
  fun apply(out: _SyncOut) =>
    MC21Runner(out)

class MC22Runner
  var _s: (String | None)

  new create(out: _SyncOut) =>
    try
      "".usize()?.string()
    then
      _s = "initialized"
    end
    out.push("try-then-can-initialize-fields", "ok")

primitive MC22Run
  fun apply(out: _SyncOut) =>
    MC22Runner(out)

class MC23Runner
  var _s: (String | None)

  new create(out: _SyncOut) =>
    var i: USize = 0
    while i < 5 do
       _s = i.string()
       i = i + 1
    else
      _s = ""
    end
    out.push("while-else-can-initialize-fields", "ok")

primitive MC23Run
  fun apply(out: _SyncOut) =>
    MC23Runner(out)

class MC24D
  let _out: _SyncOut
  let _name: String

  new create(out: _SyncOut, name': String) =>
    _out = out
    _name = name'
    _out.push("with-evaluation-order", "make " + _name)

  fun name(): String =>
    _name

  fun ref dispose() =>
    _out.push("with-evaluation-order", "dispose " + _name)

class MC24Runner
  let _out: _SyncOut

  new create(out: _SyncOut) =>
    _out = out

    _out.push("with-evaluation-order", "-- sequential --")
    let seq_res =
      with a = MC24D(_out, "1"), b = MC24D(_out, "2"), c = MC24D(_out, "3") do
        let s: String = "body " + a.name() + b.name() + c.name()
        _out.push("with-evaluation-order", s)
        s
      end
    _out.push("with-evaluation-order", "result " + seq_res)

    _out.push("with-evaluation-order", "-- nested tuple --")
    with
      a = MC24D(_out, "1"),
      (b, (c, d)) = (MC24D(_out, "2"), (MC24D(_out, "3"), MC24D(_out, "4"))),
      e = MC24D(_out, "5")
    do
      _out.push("with-evaluation-order",
        "body " + a.name() + b.name() + c.name() + d.name() + e.name())
    end

    _out.push("with-evaluation-order", "-- error in init --")
    try
      with a = MC24D(_out, "1"), b = _fail()?, c = MC24D(_out, "3") do
        _out.push("with-evaluation-order", "body")
      end
    else
      _out.push("with-evaluation-order", "caught")
    end

    _out.push("with-evaluation-order", "-- break in init --")
    var ran = false
    while not ran do
      ran = true
      with
        a = MC24D(_out, "1"),
        b = (if ran then break end; MC24D(_out, "2")),
        c = MC24D(_out, "3")
      do
        _out.push("with-evaluation-order", "body")
      end
    end
    _out.push("with-evaluation-order", "after break")

    _out.push("with-evaluation-order", "-- continue in init --")
    var count: USize = 0
    while count < 2 do
      count = count + 1
      with
        a = MC24D(_out, "1"),
        b = (if count == 1 then continue end; MC24D(_out, "2")),
        c = MC24D(_out, "3")
      do
        _out.push("with-evaluation-order", "body")
      end
    end
    _out.push("with-evaluation-order", "after continue")

    _out.push("with-evaluation-order", "-- return in init --")
    _return_in_init(true)
    _out.push("with-evaluation-order", "after return")

  fun ref _fail(): MC24D ? =>
    _out.push("with-evaluation-order", "fail")
    error

  fun ref _return_in_init(stop: Bool) =>
    with
      a = MC24D(_out, "1"),
      b = (if stop then return end; MC24D(_out, "2")),
      c = MC24D(_out, "3")
    do
      _out.push("with-evaluation-order", "body")
    end

primitive MC24Run
  fun apply(out: _SyncOut) =>
    MC24Runner(out)

primitive MC25P
  fun f(x: U8, stop: Bool): String =>
    var n: U8
    match x
    | if (n = x + 1; stop) => "guard " + n.string()
    | 1 => "case " + n.string()
    else "else " + n.string()
    end

primitive MC25Run
  fun apply(out: _SyncOut) =>
    let name = "guard-without-pattern-assigns-for-later-cases"
    out.push(name, MC25P.f(1, true))
    out.push(name, MC25P.f(1, false))
    out.push(name, MC25P.f(2, false))

class MC26Iterator
  let _out: _SyncOut
  let _name: String
  let _count: U8
  var _next: U8 = 0

  new ref create(out: _SyncOut, name: String, count: U8) =>
    _out = out
    _name = name
    _count = count

  fun ref has_next(): Bool box =>
    _out.push("for-with-bool-box", _name + " has_next")
    _next < _count

  fun ref next(): U8 ? =>
    if _next >= _count then error end
    _out.push("for-with-bool-box", _name + " next")
    _next = _next + 1

primitive MC26Run
  fun apply(out: _SyncOut) =>
    let name = "for-with-bool-box"
    for a in MC26Iterator(out, "one", 1) do
      out.push(name, a.string())
    end
    for (a, b) in
      (MC26Iterator(out, "long", 2), MC26Iterator(out, "short", 1))
    do
      out.push(name, a.string() + " " + b.string())
    end
    // The first has_next that is false is the last one called.
    for (a, b, c) in
      ( MC26Iterator(out, "first", 1),
        MC26Iterator(out, "empty", 0),
        MC26Iterator(out, "third", 1) )
    do
      out.push(name, (a + b + c).string())
    else
      out.push(name, "else")
    end

class MC27Box[A]

class val MC27Pattern[A: Any #share]
  let _result: A

  new val create(result: A) =>
    _result = result

  fun eq(that: U8): A => _result
  fun ne(that: U8): A => _result

primitive MC27P
  // A is Bool in the iftype, because B is both MC27Box[A] and MC27Box[Bool].
  fun f[A: Any #share, B: MC27Box[A]](x: A, y: (A | Bool)): String =>
    iftype B <: MC27Box[Bool] then
      let p = MC27Pattern[A](x)
      var count: U8 = 0
      repeat count = count + 1 until if count == 3 then true else x end end
      (if x then "if " else "" end) +
      (if y then "union " else "" end) +
      (match U8(0) | let n: U8 if x => "guard " else "" end) +
      (match U8(0) | p => "eq " else "" end) +
      count.string()
    else
      "not a Bool"
    end

primitive MC27Run
  fun apply(out: _SyncOut) =>
    let name = "type-parameter-that-has-to-be-bool"
    out.push(name, MC27P.f[Bool, MC27Box[Bool]](true, true))
    out.push(name, MC27P.f[Bool, MC27Box[Bool]](false, true))
    out.push(name, MC27P.f[Bool, MC27Box[Bool]](false, false))
    out.push(name, MC27P.f[U8, MC27Box[U8]](1, true))

primitive MC28P
  // No type argument is a String and a U8, so the inner iftype is never true.
  fun f[A: Any val](x: A): String =>
    iftype A <: String then
      iftype A <: U8 then
        let p = MC27Pattern[A](x)
        while x do None end
        (if x then "if " else "" end) +
        (match U8(0) | let n: U8 if x => "guard " else "" end) +
        (match U8(0) | p => "eq " else "" end)
      else
        "String"
      end
    else
      "not a String"
    end

primitive MC28Run
  fun apply(out: _SyncOut) =>
    let name = "condition-without-a-possible-value"
    out.push(name, MC28P.f[String](""))
    out.push(name, MC28P.f[U8](0))
    out.push(name, MC28P.f[Bool](true))

class MC29V
  let n: U8
  new create(n': U8) => n = n'

class MC29Ref
  var calls: U8 = 0
  fun ref eq(that: MC29V box): Bool =>
    calls = calls + 1
    that.n == 1

class MC29Box
  fun box eq(that: MC29V box): Bool => that.n == 2

class MC29Val
  new val create() => None
  fun val eq(that: MC29V box): Bool => that.n == 3

class MC29Two[A]
  let pair: (A, U8)
  new create(a: A) => pair = (consume a, 0)

primitive MC29P
  fun u(x: (MC29Ref ref | MC29Box val), n: U8): String =>
    match MC29V(n) | x => "t" else "f" end

  fun g[A: (MC29Ref ref | MC29Val val)](x: A, n: U8): String =>
    match MC29V(n) | x => "t" else "f" end

  fun h[A: (MC29Ref ref | MC29Val val)](x: MC29Two[A] ref, n: U8): String =>
    match MC29V(n) | x.pair._1 => "t" else "f" end

  fun w(x: (MC29Ref ref | MC29Box val), z: (MC29Ref ref | MC29Val val), n: U8)
    : String
  =>
    match (MC29V(n), MC29V(n + 1)) | (x, z) => "t" else "f" end

  fun c(x: (MC29Ref iso | MC29Box val), n: U8): String =>
    match MC29V(n) | (consume x) => "t" else "f" end

primitive MC29Run
  fun apply(out: _SyncOut) =>
    let name = "pattern-eq-of-each-member"
    let r: MC29Ref ref = MC29Ref
    let b: MC29Box val = recover MC29Box end
    let v = MC29Val
    out.push(name, MC29P.u(r, 1) + MC29P.u(r, 2) + MC29P.u(b, 1) +
      MC29P.u(b, 2))
    out.push(name, MC29P.g[MC29Ref ref](r, 1) + MC29P.g[MC29Ref ref](r, 3) +
      MC29P.g[MC29Val val](v, 1) + MC29P.g[MC29Val val](v, 3))
    out.push(name, MC29P.h[MC29Ref ref](MC29Two[MC29Ref ref](r), 1) +
      MC29P.h[MC29Ref ref](MC29Two[MC29Ref ref](r), 3) +
      MC29P.h[MC29Val val](MC29Two[MC29Val val](v), 1) +
      MC29P.h[MC29Val val](MC29Two[MC29Val val](v), 3))
    out.push(name, MC29P.w(b, v, 2) + MC29P.w(b, r, 2) + MC29P.w(r, v, 2))
    out.push(name, MC29P.c(recover MC29Ref end, 1) +
      MC29P.c(recover MC29Ref end, 2) + MC29P.c(b, 1) + MC29P.c(b, 2))
    out.push(name, r.calls.string() + " calls of the ref eq")
