// With U: (U8 | A ref | None), a this->U is a (this->A | None | U8). So C is a
// J and TC is a TT, because their methods return a this->U, and PC is a P,
// because its method takes the union. M takes the case of the interface. The U8
// is boxed on the way through it. Expects the values that went in, except for
// D, whose method always returns None.
actor Main
  new create(env: Env) =>
    env.out.print(M(C))
    env.out.print(M(D))
    env.out.print(M(PC))
    env.out.print(M(TC))

class A
  var n: U8 = 1

interface box J
  fun box g[U: (U8 | A ref | None)](u: this->U): (this->A | None | U8)

class C
  fun box g[U: (U8 | A ref | None)](u: this->U): this->U => u

class D
  fun box g[U: (U8 | A ref | None)](u: this->U): (this->A | None | U8) =>
    None

interface box P
  fun box p[U: (U8 | A ref | None)](u: this->U): String

class PC
  fun box p[U: (U8 | A ref | None)](u: (this->A | None | U8)): String =>
    Show(u)

interface box TT
  fun box t[U: (U8 | A ref | None)](u: this->U)
    : (((this->A | None | U8), U16) | None)

class TC
  fun box t[U: (U8 | A ref | None)](u: this->U): (this->U, U16) => (u, 77)

primitive Show
  fun apply(x: (A box | None | U8)): String =>
    match x
    | let a: A box => "A" + a.n.string()
    | None => "None"
    | let u: U8 => u.string()
    end

primitive M
  fun apply(x: Any box): String =>
    match x
    | let j: J box =>
      "J " + Show(j.g[U8](7)) + " " + Show(j.g[(U8 | None)](8)) + " "
        + Show(j.g[None](None))
    | let p: P box =>
      "P " + p.p[U8](7) + " " + p.p[(U8 | None)](8) + " " + p.p[None](None)
    | let t: TT box =>
      "TT " + tt(t.t[U8](7)) + tt(t.t[(None | U8)](7)) + tt(t.t[None](None))
    | let c: C box => "C"
    | let c: PC box => "PC"
    | let c: TC box => "TC"
    else
      "other"
    end

  fun tt(x: (((A box | None | U8), U16) | None)): String =>
    match x
    | (let a: (A box | None | U8), let b: U16) =>
      Show(a) + "," + b.string() + ";"
    | None => "none;"
    end
