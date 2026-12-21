// An `iftype` whose value goes directly to a declared type has the value of the
// branch that runs, when the branches are different struct types and when they
// are constructor calls.

class Counter
  let n: U8

  new create(n': U8) => n = n'

class Taker[A: Any #read]
  new create() => None

  fun pointer(p: Pointer[A] tag): USize => p.usize()

  fun counter(c: Counter val): U8 => c.n

class Places[A: Any #read]
  let _p: Pointer[U8] tag
  let _q: Pointer[A] tag
  var _field: Pointer[A] tag

  new create(p: Pointer[U8] tag, q: Pointer[A] tag) =>
    _p = p
    _q = q
    _field = q

  fun local(): USize =>
    let x: Pointer[A] tag = iftype A <: U8 then _p else _q end
    x.usize()

  fun ref field(): USize =>
    _field = iftype A <: U8 then _p else _q end
    _field.usize()

  fun argument(): USize =>
    Taker[A].pointer(iftype A <: U8 then _p else _q end)

  fun partial_application(): USize =>
    Taker[A]~pointer(iftype A <: U8 then _p else _q end)()

  fun result(): Pointer[A] tag =>
    iftype A <: U8 then _p else _q end

  fun early_return(early: Bool): Pointer[A] tag =>
    if early then return iftype A <: U8 then _p else _q end end
    _field

  fun all_are(address: USize): Bool =>
    (local() == address) and (argument() == address) and
      (partial_application() == address) and (result().usize() == address) and
      (early_return(true).usize() == address)

  fun constructors(): String =>
    let x: Counter val = iftype A <: U8 then Counter(1) else Counter(2) end
    x.n.string() +
      Taker[A].counter(iftype A <: U8 then Counter(3) else Counter(4) end)
        .string() +
      default().string()

  fun default(
    c: Counter val = iftype A <: U8 then Counter(5) else Counter(6) end)
    : U8
  =>
    c.n

actor Main
  new create(env: Env) =>
    let bytes: Array[U8] val = [1; 2; 3]
    let more: Array[U8] val = [4; 5; 6]
    let words: Array[U16] val = [7; 8; 9]
    let p = bytes.cpointer()
    let m = more.cpointer()
    let w = words.cpointer()

    env.out.print("distinct " +
      ((p.usize() != m.usize()) and (p.usize() != w.usize())).string())

    let taken = Places[U8](p, m)
    env.out.print("then " + taken.all_are(p.usize()).string())
    env.out.print("then field " + (taken.field() == p.usize()).string())
    env.out.print("then constructors " + taken.constructors())

    let other = Places[U16](p, w)
    env.out.print("else " + other.all_are(w.usize()).string())
    env.out.print("else field " + (other.field() == w.usize()).string())
    env.out.print("else constructors " + other.constructors())
