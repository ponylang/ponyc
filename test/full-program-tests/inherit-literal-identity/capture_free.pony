// Do not reorder: L01C must be declared before L01T.
class L01C is L01T

primitive L01Run
  fun apply(env: Env) =>
    let a = L01C.m()
    let b = a.m()
    let c = b.m()
    env.out.print(
      "literal-identity-capture-free-literal-each-depth-class-first: " +
      (a is b).string() + " " + (b is c).string())

trait L01T
  fun name(): String => "T"
  fun m(): L01T val => object val is L01T end

// Do not reorder: L02T must be declared before L02C.
trait L02T
  fun name(): String => "T"
  fun m(): L02T val => object val is L02T end

class L02C is L02T

primitive L02Run
  fun apply(env: Env) =>
    let a = L02C.m()
    let b = a.m()
    let c = b.m()
    env.out.print(
      "literal-identity-capture-free-literal-each-depth-trait-first: " +
      (a is b).string() + " " + (b is c).string())

trait L03T
  fun val m(): L03T val => object val is L03T end

class val L03C is L03T
  new val create() => None

class val L03D is L03T
  new val create() => None

primitive L03Run
  fun apply(env: Env) =>
    let a = L03C.m()
    let b = a.m()
    let d = b.m()
    let e = L03D.m()
    let f = e.m()
    env.out.print(
      "literal-identity-capture-free-literal-same-from-val-method: " +
      (a is b).string() + " " + (b is d).string() + " " +
      (a is e).string() + " " + (b is f).string())

trait L04T
  fun n(): String => "n"
  fun m(): L04T val => object val is L04T end

class L04C1 is L04T
  new create() => None

class L04C2 is L04T
  new create() => None

primitive L04Run
  fun apply(env: Env) =>
    env.out.print(
      "literal-identity-capture-free-trait-literal-same-at-every-depth: " +
      (L04C1.m() is L04C2.m()).string() + " " +
      (L04C1.m() is L04C1.m()).string() + " " +
      (L04C1.m().m() is L04C2.m().m()).string() + " " +
      (L04C1.m() is L04C1.m().m()).string())

trait L05T
  fun f(x: L05T val = object val is L05T end): L05T val => x

class val L05C is L05T
  new val create() => None

primitive L05Run
  fun apply(env: Env) =>
    let t: L05T val = L05C
    env.out.print(
      "literal-identity-default-argument-literal-same-via-class-and-trait: " +
      (L05C.f() is t.f()).string() + " " + (L05C.f() is L05C.f()).string())

trait L06T
  fun f(x: Any val = object val end): Any val => x

class val L06C is L06T
  new val create() => None

class val L06D is L06T
  new val create() => None

primitive L06Run
  fun apply(env: Env) =>
    env.out.print(
      "literal-identity-default-argument-literal-shared-by-implementers: " +
      (L06C.f() is L06D.f()).string() + " " + (L06C.f() is L06C.f()).string())

// Do not reorder: L07Run must be declared before L07G and L07P.
primitive L07Run
  fun apply(env: Env) =>
    env.out.print(
      "literal-identity-default-literal-same-across-generic-callers: " +
      (L07G.g[U8]() is L07G.g[U16]()).string() + " " +
      (L07G.g[U8]() is L07P.f()).string())

primitive L07G
  fun g[Z: Any val](): Any val => L07P.f()

primitive L07P
  fun f(x: Any val = object val end): Any val => x

trait L08T[A: Any val]
  fun n(): String => "n"
  fun m(): L08T[A] val => object val is L08T[A] end

class L08C1 is L08T[U8]
  new create() => None

class L08C2 is L08T[U8]
  new create() => None

primitive L08Run
  fun apply(env: Env) =>
    env.out.print(
      "literal-identity-generic-trait-literal-shared-same-type-arg: " +
      (L08C1.m() is L08C2.m()).string() + " " +
      (L08C1.m() is L08C1.m()).string())
