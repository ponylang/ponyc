interface CD01Pick[Q: Any val]
  fun box pick_cd01[Z: Q](z: Z): Q

class CD01Give[A: Any val]
  new create() => None
  fun box pick_cd01[Z: A](z: Z): Z => z

class CD01Provides[A: Any val] is CD01Pick[A]
  new create() => None
  fun box pick_cd01[Z: A](z: Z): Z => z

interface CD01Take[Q: Any val]
  fun box take_cd01[Z: Q](z: Z): USize

class CD01Size[A: Stringable val]
  new create() => None
  fun box take_cd01[Z: A](z: A): USize => z.string().size()

interface CD01Chain[Q: Any val]
  fun box next_cd01[Z: Q](z: Z): CD01Chain[Z] box
  fun box pick_cd01[Z: Q](z: Z): Q

class CD01Link[A: Any val]
  new create() => None
  fun box next_cd01[Z: A](z: Z): CD01Link[Z] box => CD01Link[Z]
  fun box pick_cd01[Z: A](z: Z): Z => z

primitive CD01Generic[B: Any val]
  fun pick_cd01(b: B): B =>
    let p: CD01Pick[B] box = CD01Give[B]
    p.pick_cd01[B](b)

  fun union(u: (CD01Pick[B] box | CD01Give[B] box), b: B): B =>
    u.pick_cd01[B](b)

  fun finds(x: Any box): Bool =>
    match x
    | let p: CD01Pick[B] box => true
    else
      false
    end

primitive CD01Run
  fun apply(out: _SyncOut) =>
    let case_label = "bounded-method-type-parameter-interface"
    var code: I32 = 0

    let give: CD01Pick[String] box = CD01Give[String]
    if give.pick_cd01[String]("give") != "give" then code = code + 1 end

    let provides: CD01Pick[U64] box = CD01Provides[U64]
    if provides.pick_cd01[U64](42) != 42 then code = code + 2 end

    let take: CD01Take[U64] box = CD01Size[U64]
    if take.take_cd01[U64](1234) != 4 then code = code + 4 end

    if CD01Generic[String].pick_cd01("generic") != "generic" then
      code = code + 8
    end

    if not CD01Generic[String].finds(CD01Give[String]) then code = code + 16 end
    if CD01Generic[String].finds(CD01Give[U64]) then code = code + 32 end

    let chain: CD01Chain[String] box = CD01Link[String]
    let last = chain.next_cd01[String]("a").next_cd01[String]("b")
    if last.pick_cd01[String]("chain") != "chain" then code = code + 64 end

    if CD01Generic[String].union(CD01Give[String], "union") != "union" then
      code = code + 128
    end

    if code == 0 then
      out.push(case_label, "ok")
    else
      out.exit(case_label, code)
    end

interface CD02I1
  fun ref word_cd02(x: U8): (U8 | None)
  fun ref pair_cd02(x: (U8, String)): (U8, (String | None))
  fun ref number_cd02(x: U8): (U8 | U16)
  fun ref both_cd02(x: U8): U8 ?
  fun box one_cd02() => None

interface CD02I2
  fun val word_cd02(x: (U8 | String)): U8
  fun val pair_cd02(x: ((U8 | None), U16)): ((U8 | None), String)
  fun val number_cd02(x: U16): (U16 | None)
  fun val both_cd02(x: (U8 | None)): (U8 | None)
  fun box two_cd02() => None

class CD02C
  let _n: U8

  new create(n: U8) =>
    _n = n

  fun box word_cd02(x: (U8 | String)): U8 =>
    match x
    | let y: U8 => y + _n
    | let s: String => s.size().u8() + _n
    end

  fun box pair_cd02(x: ((U8 | None), (String | U16))): (U8, String) =>
    match x
    | (let a: U8, let b: String) => (a, b)
    | (None, let b: U16) => (_n, b.string())
    else
      (0, "")
    end

  fun box number_cd02(x: (U8 | U16)): U16 =>
    match x
    | let y: U8 => y.u16() + 100
    | let y: U16 => y + 1000
    end

  fun box both_cd02(x: (U8 | None)): U8 =>
    match x
    | let y: U8 => y
    | None => _n
    end

  fun box one_cd02() => None
  fun box two_cd02() => None

primitive CD02P
  fun _label(): String => "call-intersection-any-member-order"
  fun ref_first(x: (CD02I1 ref & CD02I2 ref), o: _SyncOut) =>
    o.push(CD02P._label(), "ref " +
      x.word_cd02(10).string())
    (let a, let b) = x.pair_cd02((3, "three"))
    o.push(CD02P._label(), a.string() + " " + b.string())
    match x.number_cd02(1)
    | let y: U8 =>
      o.push(CD02P._label(), "U8 " + y.string())
    | let y: U16 =>
      o.push(CD02P._label(), "U16 " + y.string())
    end
    o.push(CD02P._label(),
      try x.both_cd02(4)?.string() else "error" end)

  fun ref_last(x: (CD02I2 ref & CD02I1 ref), o: _SyncOut) =>
    o.push(CD02P._label(), "ref " +
      x.word_cd02(10).string())
    (let a, let b) = x.pair_cd02((3, "three"))
    o.push(CD02P._label(), a.string() + " " + b.string())
    match x.number_cd02(1)
    | let y: U8 =>
      o.push(CD02P._label(), "U8 " + y.string())
    | let y: U16 =>
      o.push(CD02P._label(), "U16 " + y.string())
    end
    o.push(CD02P._label(),
      try x.both_cd02(4)?.string() else "error" end)

  fun val_first(x: (CD02I2 val & CD02I1 val), o: _SyncOut) =>
    o.push(CD02P._label(), "val " +
      x.word_cd02("four").string())
    (let a, let b) = x.pair_cd02((None, 7))
    o.push(CD02P._label(), a.string() + " " + b)
    match x.number_cd02(300)
    | let y: U16 =>
      o.push(CD02P._label(), "U16 " + y.string())
    | None => o.push(CD02P._label(), "None")
    end
    o.push(CD02P._label(), x.both_cd02(None).string())

  fun val_last(x: (CD02I1 val & CD02I2 val), o: _SyncOut) =>
    o.push(CD02P._label(), "val " +
      x.word_cd02("four").string())
    (let a, let b) = x.pair_cd02((None, 7))
    o.push(CD02P._label(), a.string() + " " + b)
    match x.number_cd02(300)
    | let y: U16 =>
      o.push(CD02P._label(), "U16 " + y.string())
    | None => o.push(CD02P._label(), "None")
    end
    o.push(CD02P._label(), x.both_cd02(None).string())

interface CD02HasOne
  fun one_cd02(): U8

interface CD02HasTwo
  fun two_cd02(): U8

class val CD02Both is (CD02HasOne & CD02HasTwo)
  let _n: U8

  new val create(n: U8) =>
    _n = n

  new ref mutable(n: U8) =>
    _n = n

  fun one_cd02(): U8 => _n
  fun two_cd02(): U8 => _n + 1

interface CD02G1
  fun get_cd02(): CD02HasOne val
  fun get_or_none_cd02(n: U8): (CD02HasOne val | None)
  fun get_pair_cd02(): (CD02HasOne val, U8)
  fun get_view_cd02(): this->CD02HasOne
  fun g1_cd02() => None

interface CD02G2
  fun get_cd02(): CD02HasTwo box
  fun get_or_none_cd02(n: U8): (CD02Both box | None)
  fun get_pair_cd02(): Any box
  fun get_view_cd02(): CD02HasTwo box
  fun g2_cd02() => None

class CD02Getter is (CD02G1 & CD02G2)
  let _view: CD02Both ref

  new create(view: CD02Both ref) => _view = view
  fun get_cd02(): CD02Both => CD02Both(10)
  fun get_or_none_cd02(n: U8): (CD02Both | None) =>
    if n > 0 then CD02Both(n) end
  fun get_pair_cd02(): (CD02Both, U8) => (CD02Both(20), 21)
  fun get_view_cd02(): this->CD02Both ref => _view

primitive CD02E1
  fun eq(that: CD02HasOne val): Bool => that.one_cd02() == 40
  fun e1() => None

primitive CD02E2
  fun eq(that: CD02HasTwo box): Bool => that.two_cd02() == 42
  fun e2() => None

class CD02Holder
  var _x: (CD02G1 & CD02G2)

  new create(x: (CD02G1 & CD02G2)) => _x = x

  fun view(): U8 =>
    let r: (this->CD02HasOne ref & this->CD02HasTwo ref) = _x.get_view_cd02()
    r.one_cd02() + r.two_cd02()

primitive CD02R
  fun one_first(x: (CD02G1 & CD02G2), o: _SyncOut) =>
    let r: (CD02HasOne val & CD02HasTwo val) = x.get_cd02()
    o.push(CD02P._label(), r.one_cd02().string() + " " +
      r.two_cd02().string())
    for n in [as U8: 0; 5].values() do
      match x.get_or_none_cd02(n)
      | let b: CD02Both val =>
        o.push(CD02P._label(), "Both " +
          b.two_cd02().string())
      | None => o.push(CD02P._label(), "None")
      end
    end
    (let b, let n) = x.get_pair_cd02()
    o.push(CD02P._label(), b.one_cd02().string() + " " +
      n.string())

  fun two_first(x: (CD02G2 & CD02G1), o: _SyncOut) =>
    let r: (CD02HasOne val & CD02HasTwo val) = x.get_cd02()
    o.push(CD02P._label(), r.one_cd02().string() + " " +
      r.two_cd02().string())
    for n in [as U8: 0; 5].values() do
      match x.get_or_none_cd02(n)
      | let b: CD02Both val =>
        o.push(CD02P._label(), "Both " +
          b.two_cd02().string())
      | None => o.push(CD02P._label(), "None")
      end
    end
    (let b, let n) = x.get_pair_cd02()
    o.push(CD02P._label(), b.one_cd02().string() + " " +
      n.string())

  fun matches(p: (CD02E1 | CD02E2), x: CD02Both, o: _SyncOut) =>
    o.push(
      CD02P._label(),
      match x
      | p => "match"
      else "no match"
      end)

primitive CD02Run
  fun apply(out: _SyncOut) =>
    CD02P.ref_first(CD02C(1), out)
    CD02P.ref_last(CD02C(1), out)
    CD02P.val_first(recover val CD02C(2) end, out)
    CD02P.val_last(recover val CD02C(2) end, out)
    let view = CD02Both.mutable(30)
    CD02R.one_first(CD02Getter(view), out)
    CD02R.two_first(CD02Getter(view), out)
    out.push(CD02P._label(), CD02Holder(CD02Getter(view)).view().string())
    CD02R.matches(CD02E1, CD02Both(40), out)
    CD02R.matches(CD02E1, CD02Both(41), out)
    CD02R.matches(CD02E2, CD02Both(40), out)
    CD02R.matches(CD02E2, CD02Both(41), out)

type CD03Pair is ((U8 | None), String)

interface CD03I1
  fun val alias_cd03(): ((U8, String) | None)
  fun val generic_cd03[A: U8 val](x: A): U8
  fun tag view_cd03(x: U8): Any tag
  fun box one_cd03() => None

interface CD03I2
  fun ref alias_cd03(): CD03Pair
  fun ref generic_cd03[A: Any val](x: A): Any val
  fun box view_cd03(x: this->U8): None
  fun box two_cd03() => None

class CD03C
  new create() => None
  fun box alias_cd03(): (U8, String) => (7, "seven")
  fun box generic_cd03[A: Any val](x: A): A => x
  fun tag view_cd03(x: U8): None => None
  fun box one_cd03() => None
  fun box two_cd03() => None

interface CD03A11
  fun ref m_cd03(x: U8): (U8 | None) ?
  fun box one_cd03() => None

interface CD03B11
  fun ref m_cd03(x: U8): (U8 | String) ?
  fun box two_cd03() => None

class CD03C11
  new create() => None
  fun ref m_cd03(x: U8): U8 ? => if x == 0 then error else x end
  fun box one_cd03() => None
  fun box two_cd03() => None

class CD03D11
  new create() => None
  fun ref m_cd03(x: U8): U8 => x
  fun box one_cd03() => None
  fun box two_cd03() => None

primitive CD03P11
  fun f(x: (CD03A11 ref & CD03B11 ref), n: U8): String =>
    try
      x.m_cd03(n)?.string()
    else "error" end

interface CD03A12
  fun ref m_cd03(): (U8 | U16 | None)
  fun box one_cd03() => None

interface CD03B12
  fun ref m_cd03(): (U8 | U16 | String)
  fun box two_cd03() => None

class CD03C12
  new create() => None
  fun ref m_cd03(): U16 => 700
  fun box one_cd03() => None
  fun box two_cd03() => None

primitive CD03P12
  fun p(x: (CD03A12 ref & CD03B12 ref)): String =>
    match x.m_cd03() | let a: U16 => a.string() else "no" end
  fun q(x: (CD03B12 ref & CD03A12 ref)): String =>
    match x.m_cd03() | let a: U16 => a.string() else "no" end

interface CD03A13
  fun ref m_cd03(): ((U8, (String | None)) | (U8, U8, U8))
  fun box one_cd03() => None

interface CD03B13
  fun ref m_cd03(): ((U8 | None), String)
  fun box two_cd03() => None

class CD03C13
  new create() => None
  fun ref m_cd03(): (U8, String) => (7, "x")
  fun box one_cd03() => None
  fun box two_cd03() => None

primitive CD03P13
  fun p(x: (CD03A13 ref & CD03B13 ref)): String =>
    match x.m_cd03() | (let a: U8, _) => a.string() end
  fun q(x: (CD03B13 ref & CD03A13 ref)): String =>
    (let a, let b) = x.m_cd03(); a.string() + b

interface CD03A14
  fun ref m_cd03(): (((U8 | None), String) | (String, String))
  fun box one_cd03() => None

interface CD03B14
  fun ref m_cd03(): (U8, (String | None))
  fun box two_cd03() => None

class CD03C14
  new create() => None
  fun ref m_cd03(): (U8, String) => (7, "x")
  fun box one_cd03() => None
  fun box two_cd03() => None

primitive CD03P14
  fun p(x: (CD03A14 ref & CD03B14 ref)): String =>
    match x.m_cd03() | (let a: U8, _) => a.string() end
  fun q(x: (CD03B14 ref & CD03A14 ref)): String =>
    (let a, let b) = x.m_cd03(); a.string() + b.string()

class CD03R15
  new iso create() => None

interface CD03A15
  fun ref m_cd03(): ((CD03R15 box, U8) | U8)
  fun box one_cd03() => None

interface CD03B15
  fun ref m_cd03(): ((CD03R15 val, U8) | U8)
  fun box two_cd03() => None

class CD03C15
  new create() => None
  fun ref m_cd03(): (CD03R15 iso^, U8) => (CD03R15, 4)
  fun box one_cd03() => None
  fun box two_cd03() => None

primitive CD03P15
  fun p(x: (CD03A15 ref & CD03B15 ref)): String =>
    match x.m_cd03() | (_, let a: U8) => a.string() | let u: U8 => "no" end

interface CD03J116
  fun box j1_cd03(): U8

interface CD03J216
  fun box j2_cd03(): U8

class CD03K16
  new val create() => None
  fun box j1_cd03(): U8 => 5
  fun box j2_cd03(): U8 => 6

interface CD03A16
  fun ref m_cd03(): (CD03J116 val | U8)
  fun box one_cd03() => None

interface CD03B16
  fun ref m_cd03(): (CD03J216 val | U8)
  fun box two_cd03() => None

class CD03C16
  new create() => None
  fun ref m_cd03(): CD03K16 val => CD03K16
  fun box one_cd03() => None
  fun box two_cd03() => None

primitive CD03P16
  fun p(x: (CD03A16 ref & CD03B16 ref)): String =>
    match x.m_cd03()
    | let a: CD03J116 val => a.j1_cd03().string()
    | let u: U8 => "no"
    end
  fun q(x: (CD03B16 ref & CD03A16 ref)): String =>
    match x.m_cd03()
    | let a: CD03J216 val => a.j2_cd03().string()
    | let u: U8 => "no"
    end

primitive CD03Run
  fun _label(): String => "call-intersection-result-of-every-member"
  fun apply(out: _SyncOut) =>
    first(CD03C, out)
    last(CD03C, out)
    out.push(_label(), "P11.f(C11, 0): " + CD03P11.f(CD03C11, 0))
    out.push(_label(), "P11.f(C11, 4): " + CD03P11.f(CD03C11, 4))
    out.push(_label(), "P11.f(D11, 0): " + CD03P11.f(CD03D11, 0))
    out.push(_label(), "P12.p(C12): " + CD03P12.p(CD03C12))
    out.push(_label(), "P12.q(C12): " + CD03P12.q(CD03C12))
    out.push(_label(), "P13.p(C13): " + CD03P13.p(CD03C13))
    out.push(_label(), "P13.q(C13): " + CD03P13.q(CD03C13))
    out.push(_label(), "P14.p(C14): " + CD03P14.p(CD03C14))
    out.push(_label(), "P14.q(C14): " + CD03P14.q(CD03C14))
    out.push(_label(), "P15.p(C15): " + CD03P15.p(CD03C15))
    out.push(_label(), "P16.p(C16): " + CD03P16.p(CD03C16))
    out.push(_label(), "P16.q(C16): " + CD03P16.q(CD03C16))

  fun first(x: (CD03I1 ref & CD03I2 ref), out: _SyncOut) =>
    (let a, let b) = x.alias_cd03()
    out.push(_label(), a.string() + " " + b)
    match x.generic_cd03[String]("generic")
    | let s: String => out.push(_label(), s)
    end
    x.view_cd03(1)
    out.push(_label(), "view")

  fun last(x: (CD03I2 ref & CD03I1 ref), out: _SyncOut) =>
    (let a, let b) = x.alias_cd03()
    out.push(_label(), a.string() + " " + b)
    match x.generic_cd03[String]("generic")
    | let s: String => out.push(_label(), s)
    end
    x.view_cd03(1)
    out.push(_label(), "view")

class CD04R
  let n: U8

  new create(n': U8) =>
    n = n'

interface CD04AnyBox
  fun box get_cd04(): Any box
  fun box one_cd04() => None

interface CD04RefPair
  fun box get_cd04(): (CD04R ref, U8)
  fun box two_cd04() => None

interface CD04ValPairOrNone
  fun box get_cd04(): ((CD04R val, U8) | None)
  fun box one_cd04() => None

interface CD04ValRefPairOrString
  fun val get_cd04(): ((CD04R ref, U8) | String)
  fun box two_cd04() => None

class CD04C
  new create() => None
  fun box get_cd04(): (CD04R iso^, U8) => (recover iso CD04R(7) end, 5)
  fun box one_cd04() => None
  fun box two_cd04() => None

interface CD04A
  fun box a_cd04(): U8

interface CD04D
  fun box d_cd04(): U8

interface CD04E
  fun box e_cd04(): U8

class CD04ADE
  new create() => None
  fun box a_cd04(): U8 => 1
  fun box d_cd04(): U8 => 2
  fun box e_cd04(): U8 => 4

type CD04AliasOfA is CD04A
type CD04AliasOfBoth is (CD04AliasOfA & CD04D)

interface CD04ReturnsAlias
  fun ref get_cd04(): (CD04AliasOfA & CD04D)
  fun ref get_or_none_cd04(): (CD04AliasOfBoth | None)
  fun box one_cd04() => None

interface CD04ReturnsE
  fun ref get_cd04(): CD04E
  fun ref get_or_none_cd04(): (CD04E | None)
  fun box two_cd04() => None

class CD04MakesADE
  new create() => None
  fun ref get_cd04(): CD04ADE => CD04ADE
  fun ref get_or_none_cd04(): CD04ADE => CD04ADE
  fun box one_cd04() => None
  fun box two_cd04() => None

primitive CD04Aliases
  fun first(x: (CD04ReturnsAlias ref & CD04ReturnsE ref)): U8 =>
    x.get_cd04().a_cd04() + x.get_cd04().d_cd04() +
      or_zero(x.get_or_none_cd04())

  fun last(x: (CD04ReturnsE ref & CD04ReturnsAlias ref)): U8 =>
    x.get_cd04().e_cd04() +
      match x.get_or_none_cd04()
      | let y: CD04E => y.e_cd04()
      | None => 0
      end

  fun or_zero(x: (CD04AliasOfBoth | None)): U8 =>
    match x
    | let y: CD04AliasOfBoth => y.d_cd04()
    | None => 0
    end

primitive CD04Run
  fun apply(out: _SyncOut) =>
    let case_label = "call-intersection-results-with-other-capabilities"
    out.push(case_label, any_box(CD04C).string())
    out.push(case_label, any_box_swapped(CD04C).string())
    out.push(case_label, pair_or_none(CD04C).string())
    out.push(case_label, pair_or_none_swapped(CD04C).string())
    out.push(case_label, CD04Aliases.first(CD04MakesADE).string())
    out.push(case_label, CD04Aliases.last(CD04MakesADE).string())

  fun any_box(x: (CD04AnyBox ref & CD04RefPair ref)): U8 =>
    match x.get_cd04()
    | (let r: CD04R ref, let u: U8) => r.n + u
    end

  fun any_box_swapped(x: (CD04RefPair ref & CD04AnyBox ref)): U8 =>
    match x.get_cd04()
    | (let r: CD04R ref, let u: U8) => r.n + u
    end

  fun pair_or_none(x: (CD04ValPairOrNone ref & CD04ValRefPairOrString ref))
    : U8 =>
    match x.get_cd04()
    | (let r: CD04R val, let u: U8) => r.n + u
    | None => 0
    end

  fun pair_or_none_swapped(
    x: (CD04ValRefPairOrString ref & CD04ValPairOrNone ref)): U8
  =>
    match x.get_cd04()
    | (let r: CD04R val, let u: U8) => r.n + u
    | None => 0
    end

class CD05S1

interface CD05A1
  fun val m_cd05(x: U8): Any box
  fun box one_cd05() => None

interface CD05B1
  fun box m_cd05(x: String): Any box
  fun box two_cd05() => None

class CD05C1
  new create() => None
  fun box m_cd05(x: (U8 | String)): Array[this->CD05S1] box =>
    Array[this->CD05S1]
  fun box one_cd05() => None
  fun box two_cd05() => None

primitive CD05P1
  fun r(x: (CD05A1 ref & CD05B1 ref)): String =>
    CD05Show.show_cd05(x.m_cd05("a"))
  fun v(x: (CD05A1 val & CD05B1 val)): String => CD05Show.show_cd05(x.m_cd05(1))

primitive CD05Show
  fun show_cd05(x: Any box): String =>
    match x
    | let _: Array[CD05S1 ref] box => "ref"
    | let _: Array[CD05S1 val] box => "val"
    | let _: Array[CD05S1 box] box => "box"
    else
      "other"
    end

class CD05S2

interface CD05A2
  fun tag view_cd05(): Any tag
  fun box one_cd05() => None

interface CD05B2
  fun box view_cd05(): (this->CD05S2 | None)
  fun box two_cd05() => None

class CD05C2
  new create() => None
  fun tag view_cd05(): None => None
  fun box one_cd05() => None
  fun box two_cd05() => None

primitive CD05P2
  fun f(x: (CD05A2 tag & CD05B2 tag)) => x.view_cd05()
  fun g(x: (CD05B2 tag & CD05A2 tag)) => x.view_cd05()

primitive CD05Run
  fun apply(out: _SyncOut) =>
    let case_label = "call-intersection-this-view"
    out.push(case_label, CD05P1.r(CD05C1))
    out.push(case_label, CD05P1.v(recover val CD05C1 end))
    CD05P2.f(CD05C2)
    CD05P2.g(CD05C2)
    out.push(case_label, "ok")

primitive CD06Show
  fun show_cd06(x: Any val): String =>
    match x
    | let y: U8 => "U8 " + y.string()
    | let y: U16 => "U16 " + y.string()
    | let y: String => y
    else
      "none"
    end

interface CD06I1
  fun ref m_cd06(x: (U8, (String | None))): String
  fun box one_cd06() => None

interface CD06I2
  fun ref m_cd06(x: ((U8 | None), String)): String
  fun box two_cd06() => None

interface CD06I3
  fun ref m_cd06(x: (None, (String | None))): String
  fun box one_cd06() => None

interface CD06I4
  fun ref m_cd06(x: ((U16 | None), None)): String
  fun box two_cd06() => None

interface CD06U1
  fun ref m_cd06(x: ((U8, (String | None)) | ((U8 | None), String))): String

interface CD06U2
  fun ref m_cd06(x: ((None, (String | None)) | ((U16 | None), None))): String

interface CD06N1
  fun ref nested_cd06(x: (Bool,
    ((U8, (String | None)) | ((U8 | None), String))))
    : String

interface CD06N2
  fun ref nested_cd06(x: (Bool,
    ((None, (String | None)) | ((U16 | None), None))))
    : String

class CD06C
  new create() => None

  fun box m_cd06(x: ((U8 | U16 | None), (String | None))): String =>
    CD06Show.show_cd06(x._1) + "/" + CD06Show.show_cd06(x._2)

  fun box nested_cd06(x: (Bool, ((U8 | U16 | None), (String | None))))
    : String =>
    x._1.string() + "/" + CD06Show.show_cd06(x._2._1) + "/" +
      CD06Show.show_cd06(x._2._2)

  fun box one_cd06() => None
  fun box two_cd06() => None

primitive CD06Run
  fun apply(out: _SyncOut) =>
    let case_label = "call-tuple-parameters-share-forwarding-method"
    let c = CD06C
    out.push(case_label, isect1(c))
    out.push(case_label, isect2(c))
    out.push(case_label, union1(c))
    out.push(case_label, union2(c))
    out.push(case_label, nested1(c))
    out.push(case_label, nested2(c))

  fun isect1(x: (CD06I1 ref & CD06I2 ref)): String =>
    x.m_cd06((7, "a")) + " " + x.m_cd06((8, None))

  fun isect2(x: (CD06I4 ref & CD06I3 ref)): String =>
    x.m_cd06((None, None)) + " " + x.m_cd06((U16(9), None))

  fun union1(x: CD06U1 ref): String =>
    x.m_cd06((7, "a")) + " " + x.m_cd06((8, None)) + " " + x.m_cd06((None, "b"))

  fun union2(x: CD06U2 ref): String =>
    x.m_cd06((None, None)) + " " + x.m_cd06((U16(9), None)) + " " +
      x.m_cd06((None, "c"))

  fun nested1(x: CD06N1 ref): String =>
    x.nested_cd06((true, (7, "a"))) + " " +
      x.nested_cd06((false, (8, None))) + " " +
      x.nested_cd06((true, (None, "b")))

  fun nested2(x: CD06N2 ref): String =>
    x.nested_cd06((true, (None, None))) + " " +
      x.nested_cd06((false, (U16(9), None))) + " " +
        x.nested_cd06((true, (None, "c")))

class val CD07Holder[A]
  new val create() => None

primitive CD07Show
  fun show_cd07(x: Any val): String =>
    match x
    | let _: CD07Holder[String ref] => "ref"
    | let _: CD07Holder[String val] => "val"
    | let _: CD07Holder[String box] => "box"
    else
      "other"
    end

interface CD07HasLook[T: Any #any]
  fun box look_cd07(): (CD07Holder[this->T] | None)

class CD07E[T: Any #any]
  new create() => None
  fun box look_cd07(): (CD07Holder[this->T] | None) => CD07Holder[this->T]

class CD07F[T: Any #any]
  new create() => None
  fun box look_cd07(): (CD07Holder[this->T] | None) => CD07Holder[this->T]

primitive CD07IsoVal[T: Any #any, A: CD07HasLook[T] iso]
  fun first(x: (A | CD07F[T] val)): String =>
    match \exhaustive\ (consume x).look_cd07()
    | let h: CD07Holder[box->T] => CD07Show.show_cd07(h)
    | None => "none"
    end

  fun last(x: (CD07F[T] val | A)): String =>
    match \exhaustive\ (consume x).look_cd07()
    | let h: CD07Holder[box->T] => CD07Show.show_cd07(h)
    | None => "none"
    end

primitive CD07TrnVal[T: Any #any, A: CD07HasLook[T] trn]
  fun first(x: (A | CD07F[T] val)): String =>
    match \exhaustive\ x.look_cd07()
    | let h: CD07Holder[box->T] => CD07Show.show_cd07(h)
    | None => "none"
    end

  fun last(x: (CD07F[T] val | A)): String =>
    match \exhaustive\ x.look_cd07()
    | let h: CD07Holder[box->T] => CD07Show.show_cd07(h)
    | None => "none"
    end

primitive CD07RefVal[T: Any #any, A: CD07HasLook[T] ref]
  fun first(x: (A | CD07F[T] val)): String =>
    match \exhaustive\ x.look_cd07()
    | let h: CD07Holder[box->T] => CD07Show.show_cd07(h)
    | None => "none"
    end

  fun last(x: (CD07F[T] val | A)): String =>
    match \exhaustive\ x.look_cd07()
    | let h: CD07Holder[box->T] => CD07Show.show_cd07(h)
    | None => "none"
    end

primitive CD07RefBox[T: Any #any, A: CD07HasLook[T] ref]
  fun first(x: (A | CD07F[T] box)): String =>
    match \exhaustive\ x.look_cd07()
    | let h: CD07Holder[box->T] => CD07Show.show_cd07(h)
    | None => "none"
    end

  fun last(x: (CD07F[T] box | A)): String =>
    match \exhaustive\ x.look_cd07()
    | let h: CD07Holder[box->T] => CD07Show.show_cd07(h)
    | None => "none"
    end

primitive CD07ValRef[T: Any #any, A: CD07HasLook[T] val]
  fun first(x: (A | CD07F[T] ref)): String =>
    match \exhaustive\ x.look_cd07()
    | let h: CD07Holder[box->T] => CD07Show.show_cd07(h)
    | None => "none"
    end

  fun last(x: (CD07F[T] ref | A)): String =>
    match \exhaustive\ x.look_cd07()
    | let h: CD07Holder[box->T] => CD07Show.show_cd07(h)
    | None => "none"
    end

primitive CD07ValBox[T: Any #any, A: CD07HasLook[T] val]
  fun first(x: (A | CD07F[T] box)): String =>
    match \exhaustive\ x.look_cd07()
    | let h: CD07Holder[box->T] => CD07Show.show_cd07(h)
    | None => "none"
    end

  fun last(x: (CD07F[T] box | A)): String =>
    match \exhaustive\ x.look_cd07()
    | let h: CD07Holder[box->T] => CD07Show.show_cd07(h)
    | None => "none"
    end

primitive CD07BoxRef[T: Any #any, A: CD07HasLook[T] box]
  fun first(x: (A | CD07F[T] ref)): String =>
    match \exhaustive\ x.look_cd07()
    | let h: CD07Holder[box->T] => CD07Show.show_cd07(h)
    | None => "none"
    end

  fun last(x: (CD07F[T] ref | A)): String =>
    match \exhaustive\ x.look_cd07()
    | let h: CD07Holder[box->T] => CD07Show.show_cd07(h)
    | None => "none"
    end

primitive CD07TrnRef[T: Any #any, A: CD07HasLook[T] trn]
  fun first(x: (A | CD07F[T] ref)): String =>
    match \exhaustive\ x.look_cd07()
    | let h: CD07Holder[box->T] => CD07Show.show_cd07(h)
    | None => "none"
    end

  fun last(x: (CD07F[T] ref | A)): String =>
    match \exhaustive\ x.look_cd07()
    | let h: CD07Holder[box->T] => CD07Show.show_cd07(h)
    | None => "none"
    end

primitive CD07TrnEphRef[T: Any #any, A: CD07HasLook[T] trn]
  fun first(x: (A | CD07F[T] ref)): String =>
    match \exhaustive\ (consume x).look_cd07()
    | let h: CD07Holder[ref->T] => CD07Show.show_cd07(h)
    | None => "none"
    end

  fun last(x: (CD07F[T] ref | A)): String =>
    match \exhaustive\ (consume x).look_cd07()
    | let h: CD07Holder[ref->T] => CD07Show.show_cd07(h)
    | None => "none"
    end

primitive CD07RefTrn[T: Any #any, A: CD07HasLook[T] ref]
  fun first(x: (A | CD07F[T] trn)): String =>
    match \exhaustive\ x.look_cd07()
    | let h: CD07Holder[box->T] => CD07Show.show_cd07(h)
    | None => "none"
    end

  fun last(x: (CD07F[T] trn | A)): String =>
    match \exhaustive\ x.look_cd07()
    | let h: CD07Holder[box->T] => CD07Show.show_cd07(h)
    | None => "none"
    end

primitive CD07RefTrnEph[T: Any #any, A: CD07HasLook[T] ref]
  fun first(x: (A | CD07F[T] trn)): String =>
    match \exhaustive\ (consume x).look_cd07()
    | let h: CD07Holder[ref->T] => CD07Show.show_cd07(h)
    | None => "none"
    end

  fun last(x: (CD07F[T] trn | A)): String =>
    match \exhaustive\ (consume x).look_cd07()
    | let h: CD07Holder[ref->T] => CD07Show.show_cd07(h)
    | None => "none"
    end

primitive CD07ValVal[T: Any #any, A: CD07HasLook[T] val]
  fun first(x: (A | CD07F[T] val)): String =>
    match \exhaustive\ x.look_cd07()
    | let h: CD07Holder[val->T] => CD07Show.show_cd07(h)
    | None => "none"
    end

  fun last(x: (CD07F[T] val | A)): String =>
    match \exhaustive\ x.look_cd07()
    | let h: CD07Holder[val->T] => CD07Show.show_cd07(h)
    | None => "none"
    end

primitive CD07ReadBox[T: Any #any, A: CD07HasLook[T] #read]
  fun first(x: (A | CD07F[T] box)): String =>
    match \exhaustive\ x.look_cd07()
    | let h: CD07Holder[box->T] => CD07Show.show_cd07(h)
    | None => "none"
    end

  fun last(x: (CD07F[T] box | A)): String =>
    match \exhaustive\ x.look_cd07()
    | let h: CD07Holder[box->T] => CD07Show.show_cd07(h)
    | None => "none"
    end

primitive CD07Run
  fun apply(out: _SyncOut) =>
    let case_label = "call-union-this-capability-of-a-type-parameter"
    let iso_val = CD07IsoVal[String ref, CD07E[String ref] iso]
    out.push(case_label, "iso_val " +
      iso_val.first(recover iso CD07E[String ref] end) + " " +
      iso_val.first(recover val CD07F[String ref] end) + " " +
      iso_val.last(recover iso CD07E[String ref] end) + " " +
      iso_val.last(recover val CD07F[String ref] end))
    let trn_val = CD07TrnVal[String ref, CD07E[String ref] trn]
    out.push(case_label, "trn_val " +
      trn_val.first(recover trn CD07E[String ref] end) + " " +
      trn_val.first(recover val CD07F[String ref] end) + " " +
      trn_val.last(recover trn CD07E[String ref] end) + " " +
      trn_val.last(recover val CD07F[String ref] end))
    let ref_val = CD07RefVal[String ref, CD07E[String ref] ref]
    out.push(case_label, "ref_val " +
      ref_val.first(CD07E[String ref]) + " " +
      ref_val.first(recover val CD07F[String ref] end) + " " +
      ref_val.last(CD07E[String ref]) + " " +
      ref_val.last(recover val CD07F[String ref] end))
    let ref_box = CD07RefBox[String ref, CD07E[String ref] ref]
    out.push(case_label, "ref_box " +
      ref_box.first(CD07E[String ref]) + " " +
      ref_box.first(recover box CD07F[String ref] end) + " " +
      ref_box.last(CD07E[String ref]) + " " +
      ref_box.last(recover box CD07F[String ref] end))
    let val_ref = CD07ValRef[String ref, CD07E[String ref] val]
    out.push(case_label, "val_ref " +
      val_ref.first(recover val CD07E[String ref] end) + " " +
      val_ref.first(CD07F[String ref]) + " " +
      val_ref.last(recover val CD07E[String ref] end) + " " +
      val_ref.last(CD07F[String ref]))
    let val_box = CD07ValBox[String ref, CD07E[String ref] val]
    out.push(case_label, "val_box " +
      val_box.first(recover val CD07E[String ref] end) + " " +
      val_box.first(recover box CD07F[String ref] end) + " " +
      val_box.last(recover val CD07E[String ref] end) + " " +
      val_box.last(recover box CD07F[String ref] end))
    let box_ref = CD07BoxRef[String ref, CD07E[String ref] box]
    out.push(case_label, "box_ref " +
      box_ref.first(recover box CD07E[String ref] end) + " " +
      box_ref.first(CD07F[String ref]) + " " +
      box_ref.last(recover box CD07E[String ref] end) + " " +
      box_ref.last(CD07F[String ref]))
    let trn_ref = CD07TrnRef[String ref, CD07E[String ref] trn]
    out.push(case_label, "trn_ref " +
      trn_ref.first(recover trn CD07E[String ref] end) + " " +
      trn_ref.first(CD07F[String ref]) + " " +
      trn_ref.last(recover trn CD07E[String ref] end) + " " +
      trn_ref.last(CD07F[String ref]))
    let trn_eph_ref = CD07TrnEphRef[String ref, CD07E[String ref] trn]
    out.push(case_label, "trn_eph_ref " +
      trn_eph_ref.first(recover trn CD07E[String ref] end) + " " +
      trn_eph_ref.first(CD07F[String ref]) + " " +
      trn_eph_ref.last(recover trn CD07E[String ref] end) + " " +
      trn_eph_ref.last(CD07F[String ref]))
    let ref_trn = CD07RefTrn[String ref, CD07E[String ref] ref]
    out.push(case_label, "ref_trn " +
      ref_trn.first(CD07E[String ref]) + " " +
      ref_trn.first(recover trn CD07F[String ref] end) + " " +
      ref_trn.last(CD07E[String ref]) + " " +
      ref_trn.last(recover trn CD07F[String ref] end))
    let ref_trn_eph = CD07RefTrnEph[String ref, CD07E[String ref] ref]
    out.push(case_label, "ref_trn_eph " +
      ref_trn_eph.first(CD07E[String ref]) + " " +
      ref_trn_eph.first(recover trn CD07F[String ref] end) + " " +
      ref_trn_eph.last(CD07E[String ref]) + " " +
      ref_trn_eph.last(recover trn CD07F[String ref] end))
    let val_val = CD07ValVal[String ref, CD07E[String ref] val]
    out.push(case_label, "val_val " +
      val_val.first(recover val CD07E[String ref] end) + " " +
      val_val.first(recover val CD07F[String ref] end) + " " +
      val_val.last(recover val CD07E[String ref] end) + " " +
      val_val.last(recover val CD07F[String ref] end))
    let read_ref = CD07ReadBox[String ref, CD07E[String ref] ref]
    out.push(case_label, "read_ref " +
      read_ref.first(CD07E[String ref]) + " " +
      read_ref.first(recover box CD07F[String ref] end) + " " +
      read_ref.last(CD07E[String ref]) + " " +
      read_ref.last(recover box CD07F[String ref] end))
    let read_val = CD07ReadBox[String ref, CD07E[String ref] val]
    out.push(case_label, "read_val " +
      read_val.first(recover val CD07E[String ref] end) + " " +
      read_val.first(recover box CD07F[String ref] end) + " " +
      read_val.last(recover val CD07E[String ref] end) + " " +
      read_val.last(recover box CD07F[String ref] end))
    let read_box = CD07ReadBox[String ref, CD07E[String ref] box]
    out.push(case_label, "read_box " +
      read_box.first(recover box CD07E[String ref] end) + " " +
      read_box.first(recover box CD07F[String ref] end) + " " +
      read_box.last(recover box CD07E[String ref] end) + " " +
      read_box.last(recover box CD07F[String ref] end))

primitive CD08Show
  fun show_cd08(x: Any val): String =>
    match x
    | let y: U8 => "U8 " + y.string()
    | let y: U16 => "U16 " + y.string()
    | let y: String => y
    else
      "none"
    end

interface CD08A1
  fun val m_cd08(x: U8): String
  fun box one_cd08() => None

interface CD08B1
  fun ref m_cd08(x: String): String
  fun box two_cd08() => None

primitive CD08P1
  fun first(x: ((CD08A1 ref & CD08B1 ref) | CD08D ref)): String => x.m_cd08("a")
  fun last(x: (CD08D ref | (CD08B1 ref & CD08A1 ref))): String => x.m_cd08("a")

interface CD08A2
  fun val m_cd08(x: U8): (String | None)
  fun box one_cd08() => None

interface CD08B2
  fun ref m_cd08(x: (U8 | None)): String
  fun box two_cd08() => None

primitive CD08P2
  fun first(x: ((CD08A2 ref & CD08B2 ref) | CD08D ref)): String =>
    x.m_cd08(None)
  fun last(x: (CD08D ref | (CD08B2 ref & CD08A2 ref))): String => x.m_cd08(None)

interface CD08A3
  fun val m_cd08(x: U8): String
  fun box one_cd08() => None

interface CD08B3
  fun ref m_cd08(x: String): String ?
  fun box two_cd08() => None

primitive CD08P3
  fun first(x: ((CD08A3 ref & CD08B3 ref) | CD08D ref)): String =>
    try x.m_cd08("a")? else "error" end

  fun last(x: (CD08D ref | (CD08B3 ref & CD08A3 ref))): String =>
    try x.m_cd08("a")? else "error" end

interface CD08A4
  fun val m_cd08(x: U8): String ?
  fun box one_cd08() => None

interface CD08B4
  fun ref m_cd08(x: String): String
  fun box two_cd08() => None

primitive CD08P4
  fun first(x: ((CD08A4 ref & CD08B4 ref) | CD08D ref)): String => x.m_cd08("a")
  fun last(x: (CD08D ref | (CD08B4 ref & CD08A4 ref))): String => x.m_cd08("a")

interface CD08A5
  fun ref m_cd08(x: U8): String
  fun box one_cd08() => None

interface CD08B5
  fun ref m_cd08(x: String): String
  fun box two_cd08() => None

primitive CD08P5
  fun first(x: ((CD08A5 ref & CD08B5 ref) | CD08D ref)): String => x.m_cd08(3)

class CD08C
  new create() => None
  fun box m_cd08(x: (U8 | String | None)): String => CD08Show.show_cd08(x)
  fun box one_cd08() => None
  fun box two_cd08() => None

class CD08D
  new create() => None
  fun box m_cd08(x: (U8 | String | None)): String => CD08Show.show_cd08(x)

interface CD08A6
  fun ref m_cd08(x: U8): U8 ?
  fun box one_cd08() => None

interface CD08B6
  fun ref m_cd08(x: U8): U8
  fun box two_cd08() => None

class CD08C6
  new create() => None
  fun ref m_cd08(x: U8): U8 => x
  fun box one_cd08() => None
  fun box two_cd08() => None

class CD08D6
  new create() => None
  fun ref m_cd08(x: U8): U8 ? => if x == 9 then error else x + 1 end

primitive CD08P6
  fun f(x: ((CD08A6 ref & CD08B6 ref) | CD08D6 ref)): String =>
    try x.m_cd08(9)?.string() else "error" end

interface CD08A7
  fun ref m_cd08(): (U8 | None)
  fun box one_cd08() => None

interface CD08B7
  fun ref m_cd08(): (U8 | String)
  fun box two_cd08() => None

class CD08C7
  new create() => None
  fun ref m_cd08(): U8 => 3
  fun box one_cd08() => None
  fun box two_cd08() => None

class CD08D7
  new create() => None
  fun ref m_cd08(): (U8 | None) => None

primitive CD08P7
  fun f(x: ((CD08A7 ref & CD08B7 ref) | CD08D7 ref)): String =>
    match x.m_cd08() | let y: U8 => y.string() | None => "none" end

interface CD08A8
  fun val m_cd08(x: U8): String
  fun box one_cd08() => None

interface CD08B8
  fun ref m_cd08(x: String): String
  fun box two_cd08() => None

class CD08C8
  new create() => None
  fun box m_cd08(x: (U8 | String)): String => "C8"
  fun box one_cd08() => None
  fun box two_cd08() => None

class CD08D8
  new create() => None
  fun box m_cd08(x: String): String => "D8"

primitive CD08P8
  fun f(x: ((CD08A8 ref & CD08B8 ref) | CD08D8 ref)): String => x.m_cd08("a")

primitive CD08Run
  fun apply(out: _SyncOut) =>
    let case_label = "call-union-with-intersection-member"
    out.push(case_label, "P1.first(C): " + CD08P1.first(CD08C))
    out.push(case_label, "P1.first(D): " + CD08P1.first(CD08D))
    out.push(case_label, "P1.last(C): " + CD08P1.last(CD08C))
    out.push(case_label, "P1.last(D): " + CD08P1.last(CD08D))
    out.push(case_label, "P2.first(C): " + CD08P2.first(CD08C))
    out.push(case_label, "P2.first(D): " + CD08P2.first(CD08D))
    out.push(case_label, "P2.last(C): " + CD08P2.last(CD08C))
    out.push(case_label, "P2.last(D): " + CD08P2.last(CD08D))
    out.push(case_label, "P3.first(C): " + CD08P3.first(CD08C))
    out.push(case_label, "P3.first(D): " + CD08P3.first(CD08D))
    out.push(case_label, "P3.last(C): " + CD08P3.last(CD08C))
    out.push(case_label, "P3.last(D): " + CD08P3.last(CD08D))
    out.push(case_label, "P4.first(C): " + CD08P4.first(CD08C))
    out.push(case_label, "P4.first(D): " + CD08P4.first(CD08D))
    out.push(case_label, "P4.last(C): " + CD08P4.last(CD08C))
    out.push(case_label, "P4.last(D): " + CD08P4.last(CD08D))
    out.push(case_label, "P5.first(C): " + CD08P5.first(CD08C))
    out.push(case_label, "P5.first(D): " + CD08P5.first(CD08D))
    out.push(case_label, "P6.f(C6): " + CD08P6.f(CD08C6))
    out.push(case_label, "P6.f(D6): " + CD08P6.f(CD08D6))
    out.push(case_label, "P7.f(C7): " + CD08P7.f(CD08C7))
    out.push(case_label, "P7.f(D7): " + CD08P7.f(CD08D7))
    out.push(case_label, "P8.f(C8): " + CD08P8.f(CD08C8))
    out.push(case_label, "P8.f(D8): " + CD08P8.f(CD08D8))

interface _CD09Greeter
  fun greet_cd09(name: String = "you"): String

interface _CD09Located
  fun where_from_cd09(l: SourceLoc = __loc): String

class _CD09WithDefault
  new create() => None
  fun greet_cd09(name: String = "me"): String => name
  fun where_from_cd09(l: SourceLoc = __loc): String => l.type_name()

class _CD09WithoutDefault
  new create() => None
  fun greet_cd09(name: String): String => name
  fun where_from_cd09(l: SourceLoc): String => l.type_name()

primitive _CD09Is[A: Any #any]
  fun greeter(): String =>
    iftype A <: _CD09Greeter #any then "yes" else "no" end

primitive CD09Run
  fun apply(out: _SyncOut) =>
    let case_label = "default-argument-kind-decides-match"
    for x in [as Any ref: _CD09WithDefault; _CD09WithoutDefault].values() do
      match x
      | let g: _CD09Greeter => out.push(case_label, "greeter " + g.greet_cd09())
      else
        out.push(case_label, "not a greeter")
      end

      try
        out.push(case_label, "located " + (x as _CD09Located).where_from_cd09())
      else
        out.push(case_label, "not located")
      end
    end

    out.push(case_label, _CD09Is[_CD09WithDefault].greeter())
    out.push(case_label, _CD09Is[_CD09WithoutDefault].greeter())

trait _CD10T
  fun f(l: SourceLoc = __loc): USize

trait _CD10V
  fun f(l: SourceLoc): USize

class _CD10A is (_CD10T & _CD10V)
  new create() => None
  fun f(l: SourceLoc = __loc): USize => l.line()

class _CD10B is _CD10T
  new create() => None
  fun f(l: SourceLoc = __loc): USize => l.line() + 100

// Do not wrap or reorder: keep _CD10P methods on consecutive single lines
// so relative __loc.line() offsets stay 1..5.
primitive _CD10P
  fun first(): USize => __loc.line()
  fun tv(x: (_CD10T & _CD10V)): USize => x.f()
  fun vt(x: (_CD10V & _CD10T)): USize => x.f()
  fun union(x: (_CD10A | _CD10B)): USize => x.f()
  fun isect_param[X: (_CD10V #read & _CD10T #read)](x: X): USize => x.f()
  fun union_param[X: (_CD10A #read | _CD10B #read)](x: X): USize => x.f()

primitive CD10Run
  fun apply(out: _SyncOut) =>
    let case_label = "default-argument-loc-on-union-and-intersection"
    let lines =
      [ _CD10P.tv(_CD10A)
        _CD10P.vt(_CD10A)
        _CD10P.union(_CD10A)
        _CD10P.union(_CD10B)
        _CD10P.isect_param[_CD10A](_CD10A)
        _CD10P.union_param[_CD10A](_CD10A)
        _CD10P.union_param[_CD10B](_CD10B) ]
    for line in lines.values() do
      out.push(case_label, (line - _CD10P.first()).string())
    end

interface val CD11Show[D: Any #any]
  fun apply(y: D): String

trait CD11Source[A: Any #any]
  fun bound[D: A](f: CD11Show[D] = {(y: D): String =>
    "default"} val, y: D): String
  =>
    "Source " + f(consume y)

  fun plain[D: A](y: (Array[D] | None) = None): String =>
    match y
    | None => "none"
    | let ys: Array[D] => "array of " + ys.size().string()
    end

  fun specialized[D: A](f: Any val = {(y: D) => None} val): String => "any"
  fun specialized[D: A](f: Any val = {(y: D) => None} val): String
    iftype A <: Any val
  =>
    "val"

trait CD11Sink[A: Any val]
  fun bound[D: A](f: CD11Show[D] = {(y: D): String =>
    "default"} val, y: D): String
  fun plain[D: A](y: (Array[D] | None) = None): String

trait CD11OtherSink[A: Any #any]
  fun specialized[D: A](f: Any val = {(y: D) => None} val): String

trait CD11Both is (
  CD11Source[String val] & CD11Sink[String val] & CD11OtherSink[String val])

class CD11FromSource is CD11Source[String val]
  new create() => None

class CD11Bounded is CD11Both
  new create() => None

  fun bound[D: String val](
    f: CD11Show[D] = {(y: D): String => "default"} val,
    y: D)
    : String
  =>
    "Bounded " + f(consume y)

  fun plain[D: String val](y: (Array[D] | None) = None): String =>
    match y
    | None => "none in Bounded"
    | let ys: Array[D] => "array in Bounded of " + ys.size().string()
    end

  fun specialized[D: String val](f: Any val = {(y: D) => None} val): String =>
    "Bounded"

trait CD11Guarded[B: Any #any]
  fun each[D: Any #any](f: Any val = {(y: D) => None} val): String => "any"
  fun each[D: Any #any](f: Any val = {(y: D) => None} val): String
    iftype D <: B
  =>
    "B"

  fun always[D: Any val](
    y: D,
    f: CD11Show[D] =
      {(y: D): String => iftype D <: U8 then "U8" else "other" end} val)
    : String
  =>
    "unguarded"

  fun always[D: Any val](
    y: D,
    f: CD11Show[D] =
      {(y: D): String => iftype D <: U8 then "U8" else "other" end} val)
    : String iftype D <: B
  =>
    f(y)

trait CD11Unguarded
  fun each[D: Any #any](f: Any val = {(y: D) => None} val): String
  fun each[D: Any #any](f: Any val = {(y: D) => None} val): String
    iftype D <: Any val

  fun always[D: Any val](
    y: D,
    f: CD11Show[D] =
      {(y: D): String => iftype D <: U8 then "U8" else "other" end} val)
    : String

trait CD11BothNarrowed is (CD11Guarded[Any val] & CD11Unguarded)

class CD11FromGuarded is CD11Guarded[Any val]
  new create() => None

class CD11Narrowed is CD11BothNarrowed
  new create() => None

  fun each[D: Any #any](f: Any val = {(y: D) => None} val): String =>
    "Narrowed any"

  fun each[D: Any #any](f: Any val = {(y: D) => None} val): String
    iftype D <: Any val
  =>
    "Narrowed val"

  fun always[D: Any val](
    y: D,
    f: CD11Show[D] =
      {(y: D): String => iftype D <: U8 then "U8" else "other" end} val)
    : String
  =>
    "Narrowed " + f(y)

primitive CD11Run
  fun apply(out: _SyncOut) =>
    let case_label = "default-argument-names-bounded-type-parameter"
    let b = CD11FromSource
    let sink: CD11Sink[String val] = CD11Bounded
    out.push(case_label, b.bound[String val](where y = "y"))
    out.push(case_label, sink.bound[String val](where y = "y"))
    out.push(case_label, b.plain[String val]() + ", " +
      sink.plain[String val](["y"]))
    out.push(case_label, b.specialized[String val]())

    let n = CD11FromGuarded
    let unguarded: CD11Unguarded = CD11Narrowed
    out.push(case_label, n.each[String val]() + " " + n.each[String ref]())
    out.push(case_label, unguarded.each[String val]() + " " +
      unguarded.each[String ref]())
    out.push(case_label, n.always[U8](1) + " " + n.always[String]("y"))
    out.push(case_label, unguarded.always[U8](1) + " " +
      unguarded.always[String]("y"))

class CD12Cell[A: Any #any*]
trait CD12T[A: Any #any]
  fun f(x: U8): U8 => x
  fun f(x: U8 = 7): U8 iftype A <: CD12Cell[String iso] ref => x
trait CD12U
class CD12E is (CD12T[CD12Cell[String iso^] ref] & CD12U)
  new create() => None
class CD12F is (CD12T[CD12Cell[String iso] ref] & CD12U)
  new create() => None
primitive CD12Run
  fun apply(out: _SyncOut) =>
    let case_label =
      "default-argument-of-intersection-not-matched-by-ephemeral-form"
    let u: (CD12T[CD12Cell[String iso^] ref] & CD12U) = CD12E
    out.push(case_label, u.f(1).string())
    for x in [as Any ref: CD12F; CD12E].values() do
      match x
      | let t: (CD12T[CD12Cell[String iso] ref] & CD12U) =>
        out.push(case_label, t.f().string())
      else out.push(case_label, "no match")
      end
    end

trait _CD13Named
  fun name_cd13(x: String = "trait"): String
  fun gap(a: String, b: String = "trait", c: String = "trait"): String =>
    a + b + c

  fun in_body(): String => name_cd13()

interface _CD13Other
  fun name_cd13(x: String = "interface"): String

class _CD13A is _CD13Named
  new create() => None
  fun name_cd13(x: String = "A"): String => x
  fun gap(a: String, b: String = "A", c: String = "c"): String => a + b + c

class _CD13B is _CD13Named
  new create() => None
  fun name_cd13(x: String = "B"): String => x
  fun gap(a: String, b: String = "B", c: String = "c"): String => a + b + c

class _CD13C is _CD13Named
  new create() => None
  fun name_cd13(x: String = "C"): String => x

class _CD13D is _CD13Named
  new create() => None
  fun name_cd13(x: String = "D"): String => x

class _CD13E is _CD13Named
  new create() => None
  fun name_cd13(x: String = "E"): String => x

class _CD13F is _CD13Named
  new create() => None
  fun name_cd13(x: String = "F"): String => x

struct _CD13S is _CD13Named
  new create() => None
  fun name_cd13(x: String = "S"): String => x

class _CD13Generic[A: (String | U8)] is _CD13Named
  new create() => None
  fun name_cd13(x: String =
    iftype A <: U8 then "U8" else "String" end): String =>
    x

type _CD13Alias is (_CD13A | _CD13B)

primitive _CD13Call
  fun of_param[T: _CD13Named #read](x: T): String => x.name_cd13()
  fun of_two[T: (_CD13A #read | _CD13B #read)](x: T): String => x.name_cd13()

class _CD13Holder
  let field: _CD13Named
  new create(x: _CD13Named) => field = x
  fun of_field(): String => field.name_cd13()

primitive CD13Run
  fun apply(out: _SyncOut) =>
    let case_label = "default-argument-of-receivers-own-method"
    let ab: (_CD13A | _CD13B) = _CD13B
    let ba: (_CD13B | _CD13A) = _CD13B
    out.push(case_label, "union: " + ab.name_cd13() + " " + ba.name_cd13())
    let alias: _CD13Alias = _CD13B
    out.push(case_label, "alias: " + alias.name_cd13())
    out.push(
      case_label,
      "parameter: " + _CD13Call.of_param[_CD13A](_CD13A) + " " +
      _CD13Call.of_param[_CD13Named](_CD13B) + " " +
      _CD13Call.of_two[_CD13B](_CD13B))
    let isect: (_CD13Named & _CD13Other) = _CD13A
    let isect': (_CD13Other & _CD13Named) = _CD13A
    out.push(case_label, "intersection: " + isect.name_cd13() + " " +
      isect'.name_cd13())
    out.push(
      case_label,
      "body: " + _CD13A.in_body() + " " + _CD13B.in_body() + " " +
      _CD13S.in_body())
    out.push(case_label, "field: " + _CD13Holder(_CD13B).of_field())
    out.push(case_label, "generic: " +
      _CD13Call.of_param[_CD13Generic[U8]](_CD13Generic[U8])
      + " " + _CD13Call.of_param[_CD13Named](_CD13Generic[String]))
    out.push(case_label, "gap: " + ab.gap("a" where c = "z") + " " +
      ab.gap("a"))

    let trait_line = recover iso String end
    trait_line.append("trait:")
    for x in [as _CD13Named: _CD13A; _CD13B; _CD13C; _CD13D; _CD13E
      _CD13F].values() do
      trait_line.append(" " + x.name_cd13())
    end
    out.push(case_label, consume trait_line)

    out.push(case_label, "given: " + ab.name_cd13("x") + " " +
      isect.name_cd13("y"))

trait _CD14Values
  fun sum(a: U8, b: (U64 | None) = None, c: (U32, U8) = (0, 0)): (U64 | None)
  fun pair(a: (U8, U64), b: U16 = 0): (Any val, Any val)
  fun part(a: U64 = 0): U64 ?

class _CD14Same is _CD14Values
  new create() => None
  fun sum(a: U8, b: (U64 | None) = 100, c: (U32, U8) = (10, 1))
    : (U64 | None)
  =>
    match b
    | let b': U64 => a.u64() + b' + c._1.u64() + c._2.u64()
    end
  fun pair(a: (U8, U64), b: U16 = 7): (Any val, Any val) => (a._2, b)
  fun part(a: U64 = 1): U64 ? => if a == 1 then error end; a

class _CD14Wider is _CD14Values
  new create() => None
  fun sum(a: (U8 | None), b: (U64 | None) = 200, c: Any val = U32(5)): U64 =>
    let c' = match c
    | let x: U32 => x.u64()
    | (let x: U32, let y: U8) => x.u64() + y.u64()
    else
      1000
    end
    let a' = match a | let x: U8 => x.u64() else 1000 end
    match b | let b': U64 => a' + b' + c' else 1000 end
  fun pair(a: (Any val, Any val), b: Any val = "b"): (U64, String) =>
    (match a._2 | let x: U64 => x else 0 end,
      match b | let x: String => x | let x: U16 => x.string() else "?" end)
  fun part(a: U64 = 2): U64 => a

interface _CD14WideResult
  fun get_cd14(x: U8 = 0): (U8 | String)
interface _CD14NarrowResult
  fun get_cd14(x: U8 = 0): U8
class _CD14Get
  new create() => None
  fun get_cd14(x: U8 = 42): U8 => x

interface _CD14WideFirst
  fun text_cd14(x: U8 = 0): (U8 | String)
interface _CD14NarrowFirst
  fun text_cd14(x: U8 = 0): String
class _CD14Text
  new create() => None
  fun text_cd14(x: U8 = 43): String => x.string()

class CD14Main
  let _label: String = "default-argument-of-receivers-own-method-values"
  let _out: _SyncOut

  new create(out: _SyncOut) =>
    _out = out
    for v in [as _CD14Values: _CD14Same; _CD14Wider].values() do
      _print("sum", v.sum(1))
      _print("sum with c", v.sum(1 where c = (3, 4)))
      _print("sum with b", v.sum(1, None))
      (let first, let second) = v.pair((1, 2))
      _print("pair", first)
      _print("pair", second)
      _print("part", try v.part()? else "error" end)
    end

    let both: (_CD14WideResult & _CD14NarrowResult) = _CD14Get
    let both': (_CD14NarrowResult & _CD14WideResult) = _CD14Get
    let narrow: _CD14NarrowResult = _CD14Get
    let wide: _CD14WideResult = _CD14Get
    _print("both", both.get_cd14())
    _print("both", both'.get_cd14())
    _print("narrow", narrow.get_cd14())
    _print("wide", wide.get_cd14())

    // Do not reorder: keep calls in CD14Main.create in order so narrow_first
    // and wide_first run before after and after'.
    let narrow_first: _CD14NarrowFirst = _CD14Text
    let wide_first: _CD14WideFirst = _CD14Text
    _print("narrow first", narrow_first.text_cd14())
    match wide_first.text_cd14()
    | let s: String => _print("wide first, a String", s)
    | let n: U8 => _print("wide first, a U8", n)
    end
    let after: (_CD14WideFirst & _CD14NarrowFirst) = _CD14Text
    let after': (_CD14NarrowFirst & _CD14WideFirst) = _CD14Text
    _print("after", after.text_cd14())
    _print("after", after'.text_cd14())

  fun ref _print(what: String, x: Any val) =>
    let s = match x
    | let y: Stringable val => y.string()
    else
      "?".clone()
    end
    _out.push(_label, what + ": " + consume s)

primitive CD14Run
  fun apply(out: _SyncOut) =>
    CD14Main(out)

class CD15Cell[A: Any #any*]

trait CD15T[A: Any #any]
  fun f(x: U8): U8 => x
  fun f(x: U8 = 7): U8 iftype A <: CD15Cell[String iso] ref => x

class CD15E is CD15T[CD15Cell[String iso^] ref]
  new create() => None

class CD15F is CD15T[CD15Cell[String iso] ref]
  new create() => None

primitive CD15Run
  fun apply(out: _SyncOut) =>
    let case_label =
      "default-argument-of-type-not-matched-because-of-ephemerality"
    let u: CD15T[CD15Cell[String iso^] ref] = CD15E
    out.push(case_label, u.f(1).string())
    for x in [as Any ref: CD15F; CD15E].values() do
      match x
      | let t: CD15T[CD15Cell[String iso] ref] =>
        out.push(case_label, t.f().string())
      else out.push(case_label, "no match")
      end
    end

class val CD16Foo

trait val CD16T
  fun tuple(i: U8): (Any val, U8) ?
  fun nested(i: U8): ((Any val, U8), U8) ?
  fun number(i: U8): U64 box ?
  fun boxed_number(i: U8): (U64 box, Any val) ?
  fun same(p: (CD16Foo, U8)): U8 ?

class val CD16C is CD16T
  fun tuple(i: U8): ((CD16Foo, U8) | (String, U8)) ? =>
    match i
    | 0 => (CD16Foo, 1)
    | 1 => ("s", 2)
    else
      error
    end

  fun nested(i: U8): (((CD16Foo, U8) | (String, U8)), U8) ? =>
    match i
    | 0 => ((CD16Foo, 3), 4)
    | 1 => (("s", 5), 6)
    else
      error
    end

  fun number(i: U8): (U64 ref | U64 val) ? =>
    if i < 2 then i.u64() + 7 else error end

  fun boxed_number(i: U8)
    : (((U64 ref | U64 val), CD16Foo) | ((U64 ref | U64 val), String)) ?
  =>
    match i
    | 0 => (U64(13), CD16Foo)
    | 1 => (U64(14), "s")
    else
      error
    end

  fun same(p: Any val): U8 ? =>
    match p
    | (let x: CD16Foo, let i: U8) => if i < 2 then i + 16 else error end
    else
      99
    end

class val CD16D is CD16T
  fun tuple(i: U8): (Any val, U8) => (CD16Foo, 9)
  fun nested(i: U8): ((Any val, U8), U8) => ((CD16Foo, 10), 11)
  fun number(i: U8): U64 => 12
  fun boxed_number(i: U8): (U64 box, Any val) => (U64(15), CD16Foo)
  fun same(p: (CD16Foo, U8)): U8 => 18

primitive CD16Run
  fun apply(out: _SyncOut) =>
    let case_label = "error-through-a-trait-with-another-result-type"
    let all: Array[CD16T] = [CD16C; CD16D]

    for t in all.values() do
      for i in [as U8: 0; 1; 2].values() do
        out.push(case_label, try t.tuple(i)?._2.string() else "error" end)
        out.push(case_label,
          try
            ((_, let x), let y) = t.nested(i)?
            x.string() + " " + y.string()
          else
            "error"
          end)
        out.push(case_label, try t.number(i)?.string() else "error" end)
        out.push(case_label,
          try t.boxed_number(i)?._1.string() else "error" end)
        out.push(case_label,
          try t.same((CD16Foo, i))?.string() else "error" end)
      end
    end

class CD17B
  new create() => None
  fun string(excited: Bool = false): String iso^ => "B".clone()

primitive CD17Run
  fun apply(out: _SyncOut) =>
    let case_label = "extra-default-argument-in-stringable"
    let s: Stringable box = CD17B
    out.push(case_label, s.string())
    let a: Any box = CD17B
    match a
    | let x: Stringable box => out.push(case_label, "Stringable " + x.string())
    else
      out.push(case_label, "no")
    end

class CD18Foo
  var v: U64 = 0

trait CD18T1
  fun ref f(a: CD18Foo, b: CD18Foo, n: U8): U64

trait CD18T2
  fun ref f(a: CD18Foo iso, b: CD18Foo iso, n: U8): U64

class CD18C is (CD18T1 & CD18T2)
  fun ref f(a: CD18Foo, b: CD18Foo, n: Any val): U64 =>
    a.v = 1
    b.v = 2
    a.v

primitive CD18Run
  fun apply(out: _SyncOut) =>
    let case_label = "forwarding-iso-and-ref-parameters-of-two-traits"
    let c: CD18C ref = CD18C
    let t1: CD18T1 ref = c
    let t2: CD18T2 ref = c
    let x: CD18Foo ref = CD18Foo
    out.push(case_label, t1.f(x, x, 1).string())
    out.push(case_label,
      t2.f(recover CD18Foo end, recover CD18Foo end, 1).string())

trait val CD19Narrows[P: Any val]
  fun narrow[X: P](x: X): P

primitive CD19ReturnsItsArgument[P: Any val] is CD19Narrows[P]
  fun narrow[X: P](x: X): X => x

trait val CD19WithGuard[P: Any #any]
  fun maybe[X: P](x: X): (P | None) => None
  fun maybe[X: P](x: X): (P | None) iftype P <: U8 => None

trait val CD19InheritsGuard[P: Any #any] is CD19WithGuard[P]

primitive CD19ReplacesGuarded[P: Any #any] is CD19InheritsGuard[P]
  fun maybe[X: P](x: X): (X | None) iftype P <: U8 => x

interface val CD19Steps[Q: Any val]
  fun step_cd19[Z: Any val, Y: Z](y: Y): (Z, CD19Steps[Z])

class val CD19ReturnsNarrower[Q: Any val]
  new val create() => None

  fun step_cd19[Z: Any val, Y: Z](y: Y): (Y, CD19ReturnsNarrower[Z]) =>
    (y, CD19ReturnsNarrower[Z])

interface val CD19Keeps[R: Any val]
  fun step_cd19[Z: Any val](z: Z): (Z, CD19Keeps[Z])

class val CD19Third[R: Any val, Q: Any val]
  let _r: R

  new val create(r: R) =>
    _r = r

  fun step_cd19[Z: Any val](z: Z): (R, CD19Same[Z]) => (_r, CD19Same[Z])

class val CD19Second[R: Any val]
  let _r: R

  new val create(r: R) =>
    _r = r

  fun step_cd19[Z: Any val](z: Z): (Z, CD19Third[R, Z]) =>
    (z, CD19Third[R, Z](_r))

class val CD19First
  new val create() => None
  fun step_cd19[Z: Any val](z: Z): (Z, CD19Second[Z]) => (z, CD19Second[Z](z))

class val CD19Same[R: Any val]
  new val create() => None
  fun step_cd19[Z: Any val](z: Z): (Z, CD19Same[Z]) => (z, CD19Same[Z])

primitive CD19Run
  fun _label(): String => "generic-method-passes-its-type-parameter-on"
  fun apply(out: _SyncOut) =>
    let narrows: CD19Narrows[Stringable val] =
      CD19ReturnsItsArgument[Stringable val]
    out.push(_label(), narrows.narrow[U8](1).string())

    let guarded: CD19WithGuard[U8] = CD19ReplacesGuarded[U8]
    out.push(_label(), guarded.maybe[U8](2).string())
    let not_guarded: CD19WithGuard[U16] = CD19ReplacesGuarded[U16]
    out.push(_label(), not_guarded.maybe[U16](3).string())

    let steps: CD19Steps[U8] = CD19ReturnsNarrower[U8]
    (let hello, let next) = steps.step_cd19[String, String]("hello")
    (let four, _) = next.step_cd19[U64, U64](4)
    out.push(_label(), hello + " " + four.string())

    keeps(out, "First", CD19First)
    keeps(out, "Same", CD19Same[U8])

  fun keeps(out: _SyncOut, name: String, value: Any val) =>
    match value
    | let k: CD19Keeps[U8] =>
      (let five, _) = k.step_cd19[String]("a")._2.step_cd19[U8](5)
      out.push(_label(), name +
        " is a Keeps " + five.string())
    else
      out.push(_label(), name +
        " isn't a Keeps")
    end

// Do not reorder within each CD20* group: call both (or call in
// CD20ConstructorCall) before only_a/only_b so ponyc reaches the
// intersection call before the single-trait implementer.
trait val CD20ResultA
  fun f(): Any val

trait val CD20ResultB
  fun f(): U8

class val CD20ResultBoth is (CD20ResultA & CD20ResultB)
  fun f(): U8 => 1

class val CD20ResultOnlyA is CD20ResultA
  fun f(): String => "a"

primitive CD20Result
  fun apply(): Bool =>
    let b = both(CD20ResultBoth)
    let a = only_a()
    b and a

  fun both(x: (CD20ResultB & CD20ResultA)): Bool =>
    x.f() == 1

  fun only_a(): Bool =>
    let a: CD20ResultA = CD20ResultOnlyA
    match a.f()
    | let s: String => s == "a"
    else false
    end

trait val CD20TupleResultA
  fun f(): Any val

trait val CD20TupleResultB
  fun f(): (U8, U8)

class val CD20TupleResultBoth is (CD20TupleResultA & CD20TupleResultB)
  fun f(): (U8, U8) => (1, 2)

class val CD20TupleResultOnlyA is CD20TupleResultA
  fun f(): (U8, String) => (1, "b")

primitive CD20TupleResult
  fun apply(): Bool =>
    let b = both(CD20TupleResultBoth)
    let a = only_a()
    b and a

  fun both(x: (CD20TupleResultB & CD20TupleResultA)): Bool =>
    x.f()._2 == 2

  fun only_a(): Bool =>
    let a: CD20TupleResultA = CD20TupleResultOnlyA
    match a.f()
    | (let n: U8, let s: String) => s == "b"
    else false
    end

trait val CD20ParameterA
  fun f(x: U8): U8

trait val CD20ParameterB
  fun f(x: (U8 | None)): U8

class val CD20ParameterBoth is (CD20ParameterA & CD20ParameterB)
  fun f(x: (U8 | None)): U8 => 3

class val CD20ParameterOnlyA is CD20ParameterA
  fun f(x: U8): U8 => x

primitive CD20Parameter
  fun apply(): Bool =>
    let b = both(CD20ParameterBoth)
    let a = only_a()
    b and a

  fun both(x: (CD20ParameterB & CD20ParameterA)): Bool =>
    x.f(None) == 3

  fun only_a(): Bool =>
    let a: CD20ParameterA = CD20ParameterOnlyA
    a.f(4) == 4

trait val CD20TupleParameterA
  fun f(x: (U8, U8)): U8

trait val CD20TupleParameterB
  fun f(x: Any val): U8

class val CD20TupleParameterBoth is (CD20TupleParameterA & CD20TupleParameterB)
  fun f(x: Any val): U8 => 5

class val CD20TupleParameterOnlyA is CD20TupleParameterA
  fun f(x: (U8, U8)): U8 => x._2

primitive CD20TupleParameter
  fun apply(): Bool =>
    let b = both(CD20TupleParameterBoth)
    let a = only_a()
    b and a

  fun both(x: (CD20TupleParameterB & CD20TupleParameterA)): Bool =>
    x.f("s") == 5

  fun only_a(): Bool =>
    let a: CD20TupleParameterA = CD20TupleParameterOnlyA
    a.f((6, 7)) == 7

trait val CD20UnionParameterA
  fun f(x: (U8, U8)): U8

trait val CD20UnionParameterB
  fun f(x: ((U8, U8) | None)): U8

class val CD20UnionParameterBoth is (CD20UnionParameterA & CD20UnionParameterB)
  fun f(x: ((U8, U8) | None)): U8 => 10

class val CD20UnionParameterOnlyA is CD20UnionParameterA
  fun f(x: (U8, U8)): U8 => x._2

primitive CD20UnionParameter
  fun apply(): Bool =>
    let b = both(CD20UnionParameterBoth)
    let a = only_a()
    b and a

  fun both(x: (CD20UnionParameterB & CD20UnionParameterA)): Bool =>
    x.f(None) == 10

  fun only_a(): Bool =>
    let a: CD20UnionParameterA = CD20UnionParameterOnlyA
    a.f((11, 12)) == 12

trait val CD20FloatResultA
  fun f(): Any val

trait val CD20FloatResultB
  fun f(): F64

class val CD20FloatResultBoth is (CD20FloatResultA & CD20FloatResultB)
  fun f(): F64 => 1.5

class val CD20FloatResultOnlyA is CD20FloatResultA
  fun f(): U8 => 15

primitive CD20FloatResult
  fun apply(): Bool =>
    let b = both(CD20FloatResultBoth)
    let a = only_a()
    b and a

  fun both(x: (CD20FloatResultB & CD20FloatResultA)): Bool =>
    x.f() == 1.5

  fun only_a(): Bool =>
    let a: CD20FloatResultA = CD20FloatResultOnlyA
    match a.f()
    | let n: U8 => n == 15
    else false
    end

trait val CD20TupleSizeA
  fun f(): Any val

trait val CD20TupleSizeB
  fun f(): (U8, U8)

class val CD20TupleSizeBoth is (CD20TupleSizeA & CD20TupleSizeB)
  fun f(): (U8, U8) => (1, 2)

class val CD20TupleSizeOnlyA is CD20TupleSizeA
  fun f(): (U8, U8, U8) => (1, 2, 16)

primitive CD20TupleSize
  fun apply(): Bool =>
    let b = both(CD20TupleSizeBoth)
    let a = only_a()
    b and a

  fun both(x: (CD20TupleSizeB & CD20TupleSizeA)): Bool =>
    x.f()._2 == 2

  fun only_a(): Bool =>
    let a: CD20TupleSizeA = CD20TupleSizeOnlyA
    match a.f()
    | (let m: U8, let n: U8, let o: U8) => o == 16
    else false
    end

trait val CD20UnionOfTuplesA
  fun f(x: (U8, U8)): U8

trait val CD20UnionOfTuplesB
  fun f(x: ((U8, U8) | (U8, None))): U8

class val CD20UnionOfTuplesBoth is (CD20UnionOfTuplesA & CD20UnionOfTuplesB)
  fun f(x: ((U8, U8) | (U8, None))): U8 => 17

class val CD20UnionOfTuplesOnlyA is CD20UnionOfTuplesA
  fun f(x: (U8, U8)): U8 => x._2

primitive CD20UnionOfTuples
  fun apply(): Bool =>
    let b = both(CD20UnionOfTuplesBoth)
    let a = only_a()
    b and a

  fun both(x: (CD20UnionOfTuplesB & CD20UnionOfTuplesA)): Bool =>
    x.f((U8(1), None)) == 17

  fun only_a(): Bool =>
    let a: CD20UnionOfTuplesA = CD20UnionOfTuplesOnlyA
    a.f((18, 19)) == 19

trait val CD20UnionOfNumbersA
  fun f(x: U8): U8

trait val CD20UnionOfNumbersB
  fun f(x: (U8 | U16)): U8

class val CD20UnionOfNumbersBoth is (CD20UnionOfNumbersA & CD20UnionOfNumbersB)
  fun f(x: (U8 | U16)): U8 => 20

class val CD20UnionOfNumbersOnlyA is CD20UnionOfNumbersA
  fun f(x: U8): U8 => x

primitive CD20UnionOfNumbers
  fun apply(): Bool =>
    let b = both(CD20UnionOfNumbersBoth)
    let a = only_a()
    b and a

  fun both(x: (CD20UnionOfNumbersB & CD20UnionOfNumbersA)): Bool =>
    x.f(U16(1)) == 20

  fun only_a(): Bool =>
    let a: CD20UnionOfNumbersA = CD20UnionOfNumbersOnlyA
    a.f(21) == 21

trait val CD20SecondParameterA
  fun f(w: U8, x: U8): U8

trait val CD20SecondParameterB
  fun f(w: U8, x: (U8 | None)): U8

class val CD20SecondParameterBoth is (
  CD20SecondParameterA & CD20SecondParameterB)
  fun f(w: U8, x: (U8 | None)): U8 => w

class val CD20SecondParameterOnlyA is CD20SecondParameterA
  fun f(w: U8, x: U8): U8 => w + x

primitive CD20SecondParameter
  fun apply(): Bool =>
    let b = both(CD20SecondParameterBoth)
    let a = only_a()
    b and a

  fun both(x: (CD20SecondParameterB & CD20SecondParameterA)): Bool =>
    x.f(22, None) == 22

  fun only_a(): Bool =>
    let a: CD20SecondParameterA = CD20SecondParameterOnlyA
    a.f(20, 3) == 23

trait val CD20NotImplemented

trait val CD20NumberInUnionA
  fun f(x: U8): U8

trait val CD20NumberInUnionB
  fun f(x: (U8 | CD20NotImplemented)): U8

class val CD20NumberInUnionBoth is (CD20NumberInUnionA & CD20NumberInUnionB)
  fun f(x: (U8 | CD20NotImplemented)): U8 => 24

class val CD20NumberInUnionOnlyA is CD20NumberInUnionA
  fun f(x: U8): U8 => x

primitive CD20NumberInUnion
  fun apply(): Bool =>
    let b = both(CD20NumberInUnionBoth)
    let a = only_a()
    b and a

  fun both(x: (CD20NumberInUnionB & CD20NumberInUnionA)): Bool =>
    x.f(U8(1)) == 24

  fun only_a(): Bool =>
    let a: CD20NumberInUnionA = CD20NumberInUnionOnlyA
    a.f(25) == 25

interface val CD20HasMin
  fun min(y: U8): U8

interface val CD20HasMax
  fun max(y: U8): U8

trait val CD20NumberInIsectA
  fun f(x: U8): U8

trait val CD20NumberInIsectB
  fun f(x: (CD20HasMin & CD20HasMax)): U8

class val CD20NumberInIsectBoth is (CD20NumberInIsectA & CD20NumberInIsectB)
  fun f(x: (CD20HasMin & CD20HasMax)): U8 => 26

class val CD20NumberInIsectOnlyA is CD20NumberInIsectA
  fun f(x: U8): U8 => x

primitive CD20NumberInIsect
  fun apply(): Bool =>
    let b = both(CD20NumberInIsectBoth)
    let a = only_a()
    b and a

  fun both(x: (CD20NumberInIsectB & CD20NumberInIsectA)): Bool =>
    x.f(U8(1)) == 26

  fun only_a(): Bool =>
    let a: CD20NumberInIsectA = CD20NumberInIsectOnlyA
    a.f(27) == 27

trait val CD20PartialA
  fun f(): U8 ?

trait val CD20PartialB
  fun f(): U8

class val CD20PartialBoth is (CD20PartialA & CD20PartialB)
  fun f(): U8 => 6

class val CD20PartialOnlyA is CD20PartialA
  fun f(): U8 ? => error

primitive CD20Partial
  fun apply(): Bool =>
    let b = both(CD20PartialBoth)
    let a = only_a()
    b and a

  fun both(x: (CD20PartialB & CD20PartialA)): Bool =>
    x.f() == 6

  fun only_a(): Bool =>
    let a: CD20PartialA = CD20PartialOnlyA
    try
      a.f()?
      false
    else
      true
    end

trait val CD20CountA
  fun f(x: U8): U8

trait val CD20CountB
  fun f(x: U8, y: U8): U8

class val CD20CountOnlyA is CD20CountA
  fun f(x: U8): U8 => x

primitive CD20Count
  fun apply(): Bool =>
    let b = both(None)
    let a = only_a()
    b and a

  fun both(x: ((CD20CountB & CD20CountA) | None)): Bool =>
    match x
    | let y: (CD20CountB & CD20CountA) => y.f(1, 2) == 3
    else true
    end

  fun only_a(): Bool =>
    let a: CD20CountA = CD20CountOnlyA
    a.f(9) == 9

trait val CD20EmptyP
trait val CD20EmptyQ

trait val CD20EmptyA
  fun f(x: U8): U8

trait val CD20EmptyB
  fun f(x: (CD20EmptyP & CD20EmptyQ)): U8

class val CD20EmptyOnlyA is CD20EmptyA
  fun f(x: U8): U8 => x

primitive CD20Empty
  fun apply(): Bool =>
    let b = both(None, None)
    let a = only_a()
    b and a

  fun both(
    x: ((CD20EmptyB & CD20EmptyA) | None),
    z: ((CD20EmptyP & CD20EmptyQ) | None)
  ): Bool
  =>
    match (x, z)
    | (let y: (CD20EmptyB & CD20EmptyA), let w: (CD20EmptyP & CD20EmptyQ)) =>
      y.f(w) == 3
    else true
    end

  fun only_a(): Bool =>
    let a: CD20EmptyA = CD20EmptyOnlyA
    a.f(28) == 28

struct CD20Point
  var x: U8 = 13

trait val CD20StructResultA
  fun f(): CD20Point

trait val CD20StructResultB
  fun f(): (U8, U8)

class val CD20StructResultOnlyA is CD20StructResultA
  fun f(): CD20Point => CD20Point

primitive CD20StructResult
  fun apply(): Bool =>
    let b = both(None)
    let a = only_a()
    b and a

  fun both(x: ((CD20StructResultB & CD20StructResultA) | None)): Bool =>
    match x
    | let y: (CD20StructResultB & CD20StructResultA) =>
      call[(CD20StructResultB & CD20StructResultA)](y)
    else true
    end

  fun call[T: CD20StructResultB](x: T): Bool =>
    x.f()._2 == 3

  fun only_a(): Bool =>
    let a: CD20StructResultA = CD20StructResultOnlyA
    a.f().x == 13

trait val CD20ConstructorA
  new val f()

trait val CD20ConstructorB
  fun f(): Any val

class val CD20ConstructorOnlyA is CD20ConstructorA
  new val f() => None
  fun n(): U8 => 14

primitive CD20Constructor
  fun apply(): Bool =>
    let b = both(None)
    let a = only_a()
    b and a

  fun both(x: ((CD20ConstructorB & CD20ConstructorA) | None)): Bool =>
    match x
    | let y: (CD20ConstructorB & CD20ConstructorA) =>
      call[(CD20ConstructorB & CD20ConstructorA)](y)
    else true
    end

  fun call[T: CD20ConstructorB](x: T): Bool =>
    x.f() is None

  fun only_a(): Bool =>
    let a: CD20ConstructorA = CD20ConstructorOnlyA.f()
    match a
    | let o: CD20ConstructorOnlyA => o.n() == 14
    else false
    end

trait CD20ConstructorCallA
  new val f()

trait CD20ConstructorCallB
  fun ref f(): Any val

class CD20ConstructorCallOnlyB is CD20ConstructorCallB
  fun ref f(): Any val => "b"

primitive CD20ConstructorCall
  fun apply(): Bool =>
    let b = call[(CD20ConstructorCallA & CD20ConstructorCallB)](None)
    let a = only_b()
    b and a

  fun call[T: CD20ConstructorCallB](x: (T | None)): Bool =>
    match x
    | let t: T => t.f() is None
    else true
    end

  fun only_b(): Bool =>
    let b: CD20ConstructorCallB = CD20ConstructorCallOnlyB
    match b.f()
    | let s: String => s == "b"
    else false
    end

primitive CD20Run
  fun apply(out: _SyncOut) =>
    let case_label = "intersection-method-of-one-member"
    if CD20Result() and CD20TupleResult() and CD20Parameter() and
      CD20TupleParameter() and CD20UnionParameter() and CD20FloatResult() and
      CD20TupleSize() and CD20UnionOfTuples() and CD20UnionOfNumbers() and
      CD20SecondParameter() and CD20NumberInUnion() and CD20NumberInIsect() and
      CD20Partial() and CD20Count() and CD20Empty() and CD20StructResult() and
      CD20Constructor() and CD20ConstructorCall()
    then
      out.exit(case_label, 1)
    end

interface CD21I
  fun box o_cd21(): U32

interface CD21J
  fun box p_cd21(): U32

interface CD21K
  fun box q_cd21(): U32

type CD21AB is (CD21I val & CD21J val)
type CD21ABRef is (CD21I ref & CD21J ref)
type CD21Again is CD21AB
type CD21Cap[A: Any val] is (CD21Has[A] val & CD21J val)

interface CD21Has[A: Any val]
  fun box o_cd21(): A

class val CD21C
  new val create() => None
  fun box o_cd21(): U32 => 1
  fun box p_cd21(): U32 => 2
  fun box q_cd21(): U32 => 3

class val CD21OnlyAB is (CD21I & CD21J)
  new val create() => None
  fun box o_cd21(): U32 => 1
  fun box p_cd21(): U32 => 2

class CD21RefHolder
  let x: (CD21ABRef & CD21K ref) = recover ref CD21C2 end

  fun box viewpoint(): U32 => x.o_cd21() + x.p_cd21() + x.q_cd21()

class CD21C2 is (CD21I & CD21J & CD21K)
  fun box o_cd21(): U32 => 1
  fun box p_cd21(): U32 => 2
  fun box q_cd21(): U32 => 3

class CD21Views[A: CD21C2 #read]
  let x: (A->CD21ABRef & A->CD21K ref)

  new create(x': (A->CD21ABRef & A->CD21K ref)) => x = x'
  fun box get(): this->(A->CD21ABRef & A->CD21K ref) => x

class CD21Holder[A: Any val]
  let x: (CD21AB & CD21K val)
  let y: (CD21Cap[A] & CD21K val)

  new create(x': (CD21AB & CD21K val), y': (CD21Cap[A] & CD21K val)) =>
    x = x'
    y = y'

  fun box field(): U32 => x.o_cd21() + x.p_cd21() + x.q_cd21()
  fun box generic(): (A, U32) => (y.o_cd21(), y.p_cd21() + y.q_cd21())

trait CD21Narrows[T: Any val]
  fun box g(t: T): U32 =>
    iftype T <: CD21K val then
      let u = t
      u.q_cd21()
    else
      0
    end

  fun box h(t: T): U32 =>
    let u = iftype T <: CD21K val then t else return 0 end
    u.q_cd21()

class CD21WithAlias is CD21Narrows[(CD21AB & CD21K val)]
class CD21WithAliasOnly is CD21Narrows[CD21AB]

primitive CD21P
  fun local(c: CD21C): U32 =>
    let x: (CD21AB & CD21K val) = c
    x.o_cd21() + x.p_cd21() + x.q_cd21()

  fun alias_of_alias(c: CD21C): U32 =>
    let x: (CD21Again & CD21K val) = c
    x.o_cd21() + x.p_cd21() + x.q_cd21()

  fun tuple(t: ((CD21AB & CD21K val), U32)): U32 =>
    t._1.o_cd21() + t._1.p_cd21() + t._1.q_cd21()

  fun union(x: ((CD21AB & CD21K val) | None)): U32 =>
    match x
    | let y: (CD21AB & CD21K val) => y.o_cd21() + y.p_cd21() + y.q_cd21()
    | None => 0
    end

  fun generic_viewpoint[A: CD21C2 #read](v: CD21Views[A]): U32 =>
    v.get().o_cd21() + v.get().p_cd21() + v.get().q_cd21()

  fun is_k(x: Any val): String =>
    match x
    | let _: (CD21AB & CD21K val) => "K"
    else
      "not K"
    end

primitive CD21Run
  fun apply(out: _SyncOut) =>
    let case_label =
      "intersection-that-starts-with-an-alias-for-an-intersection"
    let c = CD21C
    out.push(case_label, "local " + CD21P.local(c).string())
    out.push(case_label, "alias of an alias " +
      CD21P.alias_of_alias(c).string())
    out.push(case_label, "tuple " + CD21P.tuple((c, 0)).string())
    out.push(case_label, "union " + CD21P.union(c).string())
    out.push(case_label, "match " + CD21P.is_k(c) + ", " +
      CD21P.is_k(CD21OnlyAB))
    out.push(case_label, "viewpoint " + CD21RefHolder.viewpoint().string())

    out.push(
      case_label,
      "generic viewpoint " +
      CD21P.generic_viewpoint[CD21C2 box](
        CD21Views[CD21C2 box](recover box CD21C2 end)).string())

    let h = CD21Holder[U32](c, c)
    out.push(case_label, "field " + h.field().string())
    (let a, let b) = h.generic()
    out.push(case_label, "generic " + (a + b).string())

    out.push(case_label, "inherited " +
      (CD21WithAlias.g(c) + CD21WithAlias.h(c)).string())
    out.push(case_label, "inherited, not a K " +
      (CD21WithAliasOnly.g(c) + CD21WithAliasOnly.h(c)).string())

trait val CD22T1
  fun f(p: (String, String, ((String, String), String), String, String, String,
    String, String, String, String, String, String, String, String, String,
    String, String, String, String, String, String, String)): String

trait val CD22T2
  fun f(p: ((String, String),
    (String, String, String, String, String, String, String, String, String,
    String, String, String, String, String, String, String, String, String,
    String, String, String, String))): String

class val CD22C is (CD22T1 & CD22T2)
  fun f(p: Any val): String =>
    match p
    | (let a0: String, let a1: String,
      ((let a2: String, let a3: String), let a4: String), let a5: String,
      let a6: String, let a7: String, let a8: String, let a9: String,
      let a10: String, let a11: String, let a12: String, let a13: String,
      let a14: String, let a15: String, let a16: String, let a17: String,
      let a18: String, let a19: String, let a20: String, let a21: String,
      let a22: String, let a23: String) =>
      "A " + a0 + " " + a23
    | ((let b0: String, let b1: String),
      (let b2: String, let b3: String, let b4: String, let b5: String,
      let b6: String, let b7: String, let b8: String, let b9: String,
      let b10: String, let b11: String, let b12: String, let b13: String,
      let b14: String, let b15: String, let b16: String, let b17: String,
      let b18: String, let b19: String, let b20: String, let b21: String,
      let b22: String, let b23: String)) =>
      "B " + b0 + " " + b23
    else "wrong"
    end

primitive CD22Run
  fun apply(out: _SyncOut) =>
    let case_label = "method-names-tuple-parameters-of-two-traits"
    let a: CD22T1 = CD22C
    out.push(
      case_label,
      a.f(("a0", "a1", (("a2", "a3"), "a4"), "a5", "a6", "a7", "a8", "a9",
        "a10", "a11", "a12", "a13", "a14", "a15", "a16", "a17", "a18", "a19",
        "a20", "a21", "a22", "a23")))
    let b: CD22T2 = CD22C
    out.push(
      case_label,
      b.f((("b0", "b1"),
        ("b2", "b3", "b4", "b5", "b6", "b7", "b8", "b9", "b10", "b11", "b12",
        "b13", "b14", "b15", "b16", "b17", "b18", "b19", "b20", "b21", "b22",
        "b23"))))

interface val CD23Pick[Q: Any val]
  fun pick_cd23[Z: Q](z: Z): Any val

interface val CD23PickSame[Q: Any val]
  fun pick_cd23[Z: Q](z: Z): Q

class val CD23Give[A: Any val]
  new val create() => None
  fun pick_cd23[Z: A](z: Z): Z => z

interface CD23PickView[Q: Any #read]
  fun pick_cd23[Z: Q](z: Z): Any tag

class CD23GiveView[A: Any #read]
  new create() => None
  fun pick_cd23[Z: A](z: Z): Z => z

class val CD23GiveThroughThis[A: Any val]
  new val create() => None
  fun pick_cd23[Z: A](z: Z): this->Z => z

class val CD23GiveAlias[A: Any val]
  new val create() => None
  fun pick_cd23[Z: A](z: Z): Z! => z

interface val CD23PickTag[Q: Any tag]
  fun pick_cd23[Z: Q](z: Z): Q

class val CD23GiveTag[A: Any tag]
  new val create() => None
  fun pick_cd23[Z: A](z: Z): this->Z => z

interface val CD23PickShare[Q: Any #share]
  fun pick_cd23[Z: Q](z: Z): Q

class val CD23GiveShare[A: Any #share]
  new val create() => None
  fun pick_cd23[Z: A](z: Z): this->Z => z

interface CD23PickAny[Q: Any #any]
  fun pick_cd23[Z: Q](z: Z): (CD23Data iso^, U8)

class CD23GiveBack[A: Any #any]
  new create() => None
  fun pick_cd23[Z: A](z: Z): Z^ => consume z

interface CD23PickReadable[Q: Any #read]
  fun pick_cd23[Z: Q](z: Z): Q

class CD23GiveReadableAlias[A: Any #read]
  new create() => None
  fun pick_cd23[Z: A](z: Z): Z! => z

class CD23GiveReadableBack[A: Any #read]
  new create() => None
  fun pick_cd23[Z: A](z: Z): Z^ => consume z

class val CD23Other

class CD23Data

class CD23Holds[T: CD23Data #read]
  let _t: T
  new create(t: T) => _t = t

  fun of_type_parameter(): Bool =>
    let p: CD23PickView[this->T] = CD23GiveView[this->T]
    p.pick_cd23[this->T](_t) is _t

  fun alias(): Bool =>
    let p: CD23PickReadable[this->T] = CD23GiveReadableAlias[this->T]
    p.pick_cd23[this->T](_t) is _t

  fun back(): Bool =>
    let p: CD23PickReadable[this->T] = CD23GiveReadableBack[this->T]
    p.pick_cd23[this->T](_t) is _t

  fun of_class(d: this->CD23Data): Bool =>
    let p: CD23PickView[this->CD23Data] = CD23GiveView[this->CD23Data]
    p.pick_cd23[this->CD23Data](d) is d

primitive CD23Show[A: Any val]
  fun show_cd23(a: A): String =>
    let p: CD23Pick[A] = CD23Give[A]
    match p.pick_cd23[A](a)
    | (let s: String, let n: U8) => s + n.string()
    | let s: String => s
    else
      "else"
    end

  fun same(a: A): A =>
    let p: CD23PickSame[A] = CD23Give[A]
    p.pick_cd23[A](a)

  fun through_this(a: A): A =>
    let p: CD23PickSame[A] = CD23GiveThroughThis[A]
    p.pick_cd23[A](a)

  fun alias(a: A): A =>
    let p: CD23PickSame[A] = CD23GiveAlias[A]
    p.pick_cd23[A](a)

  fun in_a_match(g: (CD23GiveThroughThis[A] | CD23Other)): String =>
    match \exhaustive\ g
    | let p: CD23PickSame[A] => "give"
    | let o: CD23Other => "other"
    end

class CD23View[A: Any #read]
  new create() => None
  fun apply(a: val->A): val->A =>
    let p: CD23PickSame[val->A] = CD23GiveThroughThis[val->A]
    p.pick_cd23[val->A](a)

primitive CD23Run
  fun apply(out: _SyncOut) =>
    let case_label = "method-type-parameter-bounded-by-a-tuple"
    out.push(case_label, CD23Show[String].show_cd23("string"))
    out.push(case_label, CD23Show[(String, U8)].show_cd23(("tuple", 1)))
    out.push(case_label,
      CD23Show[(String | (String, U8))].show_cd23(("union", 2)))
    out.push(case_label, CD23Show[(String, U8)].same(("same", 3))._1)

    let p: CD23Pick[(String, U8)] = CD23Give[(String, U8)]
    match p.pick_cd23[(String, U8)](("direct", 4))
    | (let s: String, let n: U8) => out.push(case_label, s + n.string())
    end

    out.push(case_label, CD23Show[(String, U8)].through_this(("this", 5))._1)
    out.push(case_label, CD23Show[(String, U8)].alias(("alias", 6))._1)
    match CD23Show[(String | (String, U8))].through_this("union")
    | let s: String => out.push(case_label, s)
    end
    out.push(case_label,
      CD23Show[(String, U8)].in_a_match(CD23GiveThroughThis[(String, U8)]))
    out.push(case_label, CD23View[String]("view"))

    let same: CD23PickSame[(U8, U8)] = CD23GiveAlias[(U8, U8)]
    out.push(case_label, same.pick_cd23[(U8, U8)]((7, 8))._2.string())
    let same': CD23PickSame[(U8, U8)] = CD23GiveThroughThis[(U8, U8)]
    out.push(case_label, same'.pick_cd23[(U8, U8)]((8, 9))._2.string())

    let h = CD23Holds[CD23Data](CD23Data)
    out.push(case_label, h.of_type_parameter().string())
    out.push(case_label, h.of_class(CD23Data).string())
    out.push(case_label, h.alias().string())
    out.push(case_label, h.back().string())

    let d: CD23Data tag = CD23Data
    let tags: CD23PickTag[(CD23Data tag, CD23Data tag)] =
      CD23GiveTag[(CD23Data tag, CD23Data tag)]
    out.push(case_label,
      (tags.pick_cd23[(CD23Data tag, CD23Data tag)]((d, d))._2 is d).string())
    let share: CD23PickShare[(CD23Data tag, String)] =
      CD23GiveShare[(CD23Data tag, String)]
    out.push(case_label,
      share.pick_cd23[(CD23Data tag, String)]((d, "share"))._2)
    let any: CD23PickAny[(CD23Data iso, U8)] = CD23GiveBack[(CD23Data iso, U8)]
    out.push(case_label,
      any.pick_cd23[(CD23Data iso, U8)]((recover CD23Data end, 10))._2.string())

trait CD24T
  fun t_method(): U64 => 7

type CD24TA is CD24T

trait CD24E
  fun eq(that: Any box): Bool => false

primitive CD24Outer
  fun make(): Bool =>
    let p = object val
      fun f(): Bool => eq(this) and not ne(this)
    end
    p.f()

class CD24Main
  new create(out: _SyncOut) =>
    let case_label = "object-literal-bare-inherited-and-comparable-calls"
    let t_method: U64 = 3
    let inherited = object is CD24TA
      fun f(): U64 => t_method()
    end
    let inherited_eq = object val is CD24E
      fun f(): Bool => eq(this)
    end
    let l = {(): Bool => eq(this)}
    let captured = recover val
      let eq = {(that: Any box): Bool => false} val
      object val
        fun f(): Bool => eq(this)
      end
    end

    let result: String val =
      CD24Outer.make().string() + " " + inherited.f().string() + " " +
        t_method.string() + " " + inherited_eq.f().string() + " " +
        l().string() + " " + captured.f().string()

    if result == "true 7 3 false true false" then
      out.exit(case_label, 1)
    else
      out.push(case_label, result)
    end

primitive CD24Run
  fun apply(out: _SyncOut) =>
    CD24Main(out)

class CD25V

class CD25C
  let _v: CD25V

  new create(v: CD25V) => _v = v
  fun box same(x: this->CD25V ref): Bool => x is _v
  fun box both(x: this->CD25V ref, y: CD25V box): Bool =>
    (x is _v) and (y is _v)
  fun box part(x: (this->CD25V ref | None)): Bool => x is _v
  fun box diff(x: this->CD25V ref, y: CD25V box): Bool =>
    (x is _v) and (y isnt _v)
  fun box get(): this->CD25V ref => _v

class CD25E
  let _c: CD25C
  let _v: CD25V

  new create(v: CD25V) =>
    _c = CD25C(v)
    _v = v

  fun box bound(): Bool => (_c~same(_v))()
  fun box unbound(): Bool => (_c~same())(_v)
  fun box result(): Bool => (_c~get())() is _v

primitive CD25G
  fun bang[X](x: X!): X! => x
  fun list[X](x: Array[X!] box): USize => x.size()
  fun opt[X](x: (X | None)): Bool => x is None
  fun wide[X: Any val](x: (((X | U8), U8) | None)): U8 =>
    match x
    | (let n: U8, let m: U8) => n + m
    | (let n: Any tag, let m: U8) => 50 + m
    else
      0
    end
  fun pair[X: Any val](x: (((X | None), U8) | None)): U8 =>
    match x
    | (None, let n: U8) => n
    else
      0
    end

interface CD25Maker
  new ref make_cd25()

class CD25M
  let made: U8

  new ref make_cd25() => made = 7

interface CD25First
  fun box second_cd25(x: U8, y: U8 = 7): U8

interface CD25Second
  fun box second_cd25(x: U8, y: U8 = 9): U8

class CD25Pair
  fun box second_cd25(x: U8, y: U8 = 3): U8 => y

primitive CD25P
  fun call(f: {box (): Bool} box): Bool => f()

  fun correlated(c: CD25C, v: CD25V): Bool => call(c~same(v))
  fun two(c: CD25C, v: CD25V): Bool => call(c~both(v, v))
  fun named(c: CD25C, v: CD25V): Bool => call(c~both(where y = v, x = v))
  fun order(c: CD25C, v: CD25V, w: CD25V): Bool =>
    call(c~diff(where y = w, x = v))
  fun union(c: CD25C, v: CD25V): Bool => call(c~part(v))
  fun of_val(c: CD25C val, v: CD25V val): Bool => call(c~same(v))
  fun of_type_param[X: CD25C ref](c: X, v: CD25V): Bool => call(c~same(v))

  fun narrowed[X](x: X!, y: Array[X!] box): Bool =>
    iftype X <: Any #share then
      ((CD25G~bang[X](x))() is x) and ((CD25G~list[X](y))() == 1)
    else
      false
    end

  fun literal[X: Any val](): Bool =>
    iftype X <: String then
      let f = CD25G~wide[X](("a", 1))
      f() == 51
    else
      false
    end

  fun default[X: CD25First ref](x: X): Bool =>
    iftype X <: CD25Second ref then
      ((x~second_cd25(1))() == 3) and (x.second_cd25(1) == 3)
    else
      false
    end

  fun none[X: Any val](): Bool =>
    iftype X <: String val then
      (CD25G~opt[X](None))() and ((CD25G~pair[X]((None, 5)))() == 5)
    else
      false
    end

  fun maker[X: CD25Maker ref](x: X): Bool =>
    iftype X <: CD25M ref then (x~make_cd25())().made == 7 else false end

primitive CD25Run
  fun apply(out: _SyncOut) =>
    let case_label = "partial-application-box-apply"
    let v: CD25V = CD25V
    let c: CD25C = CD25C(v)
    let e: CD25E = CD25E(v)
    let w: CD25V val = recover CD25V end
    let d: CD25C val = recover CD25C(CD25V) end
    var bits: I32 = 0
    if CD25P.correlated(c, v) and not CD25P.correlated(c, CD25V) then
      bits = bits + 1
    end
    if CD25P.two(c, v) and CD25P.named(c, v) and CD25P.order(c, v, CD25V) and
      not CD25P.order(c, CD25V, v)
    then
      bits = bits + 2
    end
    if CD25P.union(c, v) and CD25P.of_val(d, d.get()) and
      not CD25P.of_val(d, w) then
      bits = bits + 4
    end
    if CD25P.of_type_param[CD25C](c, v) then bits = bits + 8 end
    if e.bound() and e.unbound() and e.result() then bits = bits + 16 end
    if CD25P.narrowed[String val]("a", ["b"]) and CD25P.none[String val]() and
      CD25P.literal[String]() and CD25P.maker[CD25M](CD25M.make_cd25()) and
        CD25P.default[CD25Pair](CD25Pair)
    then
      bits = bits + 32
    end
    out.exit(case_label, bits)

primitive CD26NegDefault
  fun apply(prec: USize = -1): USize => prec

primitive CD26BinopDefault
  fun apply(x: USize = 0 + 1): USize => x

primitive CD26GenericNegDefault
  fun apply[A: Stringable val](x: USize = -1): USize => x

class val CD26LiteralDefaultConstructor
  let value: USize
  new val create(prec: USize = -1) =>
    value = prec

primitive CD26Run
  fun apply(out: _SyncOut) =>
    let case_label = "partial-application-method-literal-default"
    let f = CD26NegDefault~apply()
    let a = f()

    let g = CD26BinopDefault~apply()
    let b = g()

    let h = CD26GenericNegDefault~apply[String]()
    let c = h()

    let i = CD26LiteralDefaultConstructor~create()
    let d = i().value

    if (a == USize.max_value()) and (b == 1) and (c == USize.max_value())
      and (d == USize.max_value())
    then
      out.exit(case_label, 42)
    end

class CD27Cell[A: Any #any*]
interface val _CD27J
  fun f_cd27(x: U8): U8
trait val CD27T[A: Any #any]
  fun f_cd27(x: U8): U8 => x
  fun f_cd27(x: U8 = 7): U8 iftype A <: CD27Cell[String iso] ref => x
class val CD27E is CD27T[CD27Cell[String iso^] ref]
  new val create() => None
class val CD27F is CD27T[CD27Cell[String iso] ref]
  new val create() => None
primitive CD27P
  fun g[X: CD27T[CD27Cell[String iso] ref] val](x: X): U8 =>
    iftype X <: _CD27J val then (x~f_cd27())() else 0 end
primitive CD27Run
  fun apply(out: _SyncOut) =>
    let case_label = "partial-application-of-type-not-matched-by-ephemeral-form"
    let u: CD27T[CD27Cell[String iso^] ref] = CD27E
    out.push(case_label, u.f_cd27(1).string())
    for x in [as Any val: CD27F; CD27E].values() do
      match x
      | let t: CD27T[CD27Cell[String iso] ref] =>
        out.push(case_label,
          CD27P.g[CD27T[CD27Cell[String iso] ref] val](t).string())
      end
    end

interface _CD28All
  fun apply(x: U8, y: U8): U8

interface _CD28Omits
  fun apply(x: U8 = 1, y: U8 = 1): U8

interface _CD28AllLoc
  fun apply(x: U8, y: SourceLoc): U8

interface _CD28OmitsLoc
  fun apply(x: U8 = 1, y: SourceLoc = _CD28Where()): U8

primitive _CD28Where
  fun apply(l: SourceLoc = __loc): SourceLoc => l

class val _CD28C
  new val create() => None
  fun f(x: U8 = 5, y: U8): U8 => x + y
  fun loc(x: U8 = 5, y: SourceLoc = __loc): U8 => x

class _CD28D
  new create() => None
  fun apply(x: U8 = 4, y: U8 = 2): U8 => x + y

class _CD28DLoc
  new create() => None
  fun apply(x: U8 = 4, y: SourceLoc = _CD28Where()): U8 => x

primitive CD28Run
  fun apply(out: _SyncOut) =>
    let case_label =
      "partial-application-that-is-only-in-part-of-an-intersection"
    let a: _CD28All = _CD28C~f()
    let b: (_CD28All & _CD28Omits) = _CD28D
    let c: (_CD28Omits & _CD28All) = _CD28D
    out.push(
      case_label,
      a(1, 2).string() + " " + b(3).string() + " " + b().string() + " " +
      c().string())
    let d: _CD28AllLoc = _CD28C~loc()
    let e: (_CD28AllLoc & _CD28OmitsLoc) = _CD28DLoc
    let f: (_CD28OmitsLoc & _CD28AllLoc) = _CD28DLoc
    out.push(
      case_label,
      d(1, _CD28Where()).string() + " " + e(3).string() + " " +
      e().string() + " " + f().string())

class CD29C[A: Any val]
  fun apply(a: A): Bool =>
    let g = object fun g(x: A): A => x end
    (g == g) and not (g != g)

primitive CD29Run
  fun apply(out: _SyncOut) =>
    let case_label = "stateless-literal-eq-ne"
    let p = object fun f(): U8 => 1 end
    let f = {() => None}

    let q = object
      new make() => None
      fun val one(): U8 => 1
    end
    let x: Any val = f
    let m: U8 = match x | p => 1 | f => 3 else 2 end

    if (p == p) and not (p != p) and (f == f) and not (f != f)
      and CD29C[U8](1) and (q.make().one() == 1) and (q.make() == q) and
        (m == 3)
    then
      out.exit(case_label, 1)
    end

trait CD30CtorA
  new val f()

trait CD30FunB
  fun ref f(): Any val

trait val CD30FunC
  fun val f(): Any val

class CD30C is (CD30FunB & CD30FunC)
  fun box f(): U8 => 5

// Do not reorder: keep calls in CD30Run in order to preserve reach order.
primitive CD30Run
  fun apply(out: _SyncOut) =>
    call[(CD30CtorA & CD30FunB)](None)
    only_b()
    only_c(out)

  fun call[T: CD30FunB](x: (T | None)): Bool =>
    match x
    | let t: T => t.f() is None
    else
      true
    end

  fun only_b() =>
    let b: CD30FunB = CD30C
    b.f()

  fun only_c(out: _SyncOut) =>
    let v: CD30FunC = CD30C

    match v.f()
    | let n: U8 =>
      out.push("trait-constructor-and-funs-of-one-name", n.string())
    else
      out.push("trait-constructor-and-funs-of-one-name", "wrong")
    end
