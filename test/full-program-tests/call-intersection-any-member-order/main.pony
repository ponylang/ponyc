interface I1
  fun ref word(x: U8): (U8 | None)
  fun ref pair(x: (U8, String)): (U8, (String | None))
  fun ref number(x: U8): (U8 | U16)
  fun ref both(x: U8): U8 ?
  fun box one() => None

interface I2
  fun val word(x: (U8 | String)): U8
  fun val pair(x: ((U8 | None), U16)): ((U8 | None), String)
  fun val number(x: U16): (U16 | None)
  fun val both(x: (U8 | None)): (U8 | None)
  fun box two() => None

class C
  let _n: U8

  new create(n: U8) =>
    _n = n

  fun box word(x: (U8 | String)): U8 =>
    match x
    | let y: U8 => y + _n
    | let s: String => s.size().u8() + _n
    end

  fun box pair(x: ((U8 | None), (String | U16))): (U8, String) =>
    match x
    | (let a: U8, let b: String) => (a, b)
    | (None, let b: U16) => (_n, b.string())
    else
      (0, "")
    end

  fun box number(x: (U8 | U16)): U16 =>
    match x
    | let y: U8 => y.u16() + 100
    | let y: U16 => y + 1000
    end

  fun box both(x: (U8 | None)): U8 =>
    match x
    | let y: U8 => y
    | None => _n
    end

  fun box one() => None
  fun box two() => None

primitive P
  fun ref_first(x: (I1 ref & I2 ref), o: OutStream) =>
    o.print("ref " + x.word(10).string())
    (let a, let b) = x.pair((3, "three"))
    o.print(a.string() + " " + b.string())
    match x.number(1)
    | let y: U8 => o.print("U8 " + y.string())
    | let y: U16 => o.print("U16 " + y.string())
    end
    o.print(try x.both(4)?.string() else "error" end)

  fun ref_last(x: (I2 ref & I1 ref), o: OutStream) =>
    o.print("ref " + x.word(10).string())
    (let a, let b) = x.pair((3, "three"))
    o.print(a.string() + " " + b.string())
    match x.number(1)
    | let y: U8 => o.print("U8 " + y.string())
    | let y: U16 => o.print("U16 " + y.string())
    end
    o.print(try x.both(4)?.string() else "error" end)

  fun val_first(x: (I2 val & I1 val), o: OutStream) =>
    o.print("val " + x.word("four").string())
    (let a, let b) = x.pair((None, 7))
    o.print(a.string() + " " + b)
    match x.number(300)
    | let y: U16 => o.print("U16 " + y.string())
    | None => o.print("None")
    end
    o.print(x.both(None).string())

  fun val_last(x: (I1 val & I2 val), o: OutStream) =>
    o.print("val " + x.word("four").string())
    (let a, let b) = x.pair((None, 7))
    o.print(a.string() + " " + b)
    match x.number(300)
    | let y: U16 => o.print("U16 " + y.string())
    | None => o.print("None")
    end
    o.print(x.both(None).string())

// The methods of G1 and G2 return types with different capabilities, and the eq
// methods of E1 and E2 take such types.
interface HasOne
  fun one(): U8

interface HasTwo
  fun two(): U8

class val Both is (HasOne & HasTwo)
  let _n: U8

  new val create(n: U8) =>
    _n = n

  new ref mutable(n: U8) =>
    _n = n

  fun one(): U8 => _n
  fun two(): U8 => _n + 1

interface G1
  fun get(): HasOne val
  fun get_or_none(n: U8): (HasOne val | None)
  fun get_pair(): (HasOne val, U8)
  fun get_view(): this->HasOne
  fun g1() => None

interface G2
  fun get(): HasTwo box
  fun get_or_none(n: U8): (Both box | None)
  fun get_pair(): Any box
  fun get_view(): HasTwo box
  fun g2() => None

class Getter is (G1 & G2)
  let _view: Both ref

  new create(view: Both ref) => _view = view
  fun get(): Both => Both(10)
  fun get_or_none(n: U8): (Both | None) => if n > 0 then Both(n) end
  fun get_pair(): (Both, U8) => (Both(20), 21)
  fun get_view(): this->Both ref => _view

primitive E1
  fun eq(that: HasOne val): Bool => that.one() == 40
  fun e1() => None

primitive E2
  fun eq(that: HasTwo box): Bool => that.two() == 42
  fun e2() => None

class Holder
  var _x: (G1 & G2)

  new create(x: (G1 & G2)) => _x = x

  fun view(): U8 =>
    let r: (this->HasOne ref & this->HasTwo ref) = _x.get_view()
    r.one() + r.two()

primitive R
  fun one_first(x: (G1 & G2), o: OutStream) =>
    let r: (HasOne val & HasTwo val) = x.get()
    o.print(r.one().string() + " " + r.two().string())
    for n in [as U8: 0; 5].values() do
      match x.get_or_none(n)
      | let b: Both val => o.print("Both " + b.two().string())
      | None => o.print("None")
      end
    end
    (let b, let n) = x.get_pair()
    o.print(b.one().string() + " " + n.string())

  fun two_first(x: (G2 & G1), o: OutStream) =>
    let r: (HasOne val & HasTwo val) = x.get()
    o.print(r.one().string() + " " + r.two().string())
    for n in [as U8: 0; 5].values() do
      match x.get_or_none(n)
      | let b: Both val => o.print("Both " + b.two().string())
      | None => o.print("None")
      end
    end
    (let b, let n) = x.get_pair()
    o.print(b.one().string() + " " + n.string())

  fun matches(p: (E1 | E2), x: Both, o: OutStream) =>
    o.print(match x | p => "match" else "no match" end)

actor Main
  new create(env: Env) =>
    P.ref_first(C(1), env.out)
    P.ref_last(C(1), env.out)
    P.val_first(recover val C(2) end, env.out)
    P.val_last(recover val C(2) end, env.out)
    let view = Both.mutable(30)
    R.one_first(Getter(view), env.out)
    R.two_first(Getter(view), env.out)
    env.out.print(Holder(Getter(view)).view().string())
    R.matches(E1, Both(40), env.out)
    R.matches(E1, Both(41), env.out)
    R.matches(E2, Both(40), env.out)
    R.matches(E2, Both(41), env.out)
