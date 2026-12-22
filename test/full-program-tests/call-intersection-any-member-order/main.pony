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

actor Main
  new create(env: Env) =>
    P.ref_first(C(1), env.out)
    P.ref_last(C(1), env.out)
    P.val_first(recover val C(2) end, env.out)
    P.val_last(recover val C(2) end, env.out)
