primitive L09P
  fun f[A: Any val](): {(): U8} val => {(): U8 => 1}

primitive L09Run
  fun apply(env: Env) =>
    let a = L09P.f[U8]()
    let b = L09P.f[String]()
    env.out.print(
      "literal-identity-lambda-in-generic-method-same-for-all-type-args: " +
      (a is b).string() + " " + ((digestof a) == (digestof b)).string())

// Do not reorder: L10C2 (U8) must be declared before L10C1 (U16).
trait L10T[A: Any val]
  fun app(f: {(U64): U64} val): {(U64): U64} val => f
  fun g(): {(U64): U64} val =>
    iftype A <: U8 then app({(x) => x + 1}) else app({(x) => x + 2}) end

class L10C2 is L10T[U8]
  new create() => None

class L10C1 is L10T[U16]
  new create() => None

primitive L10Run
  fun apply(env: Env) =>
    env.out.print(
      "literal-identity-lambda-in-iftype-branches-first-class-can-run: " +
      L10C2.g()(1).string() + " " + L10C1.g()(1).string())

// Do not reorder: L11C1 (U16) must be declared before L11C2 (U8).
trait L11T[A: Any val]
  fun app(f: {(U64): U64} val): {(U64): U64} val => f
  fun g(): {(U64): U64} val =>
    iftype A <: U8 then app({(x) => x + 1}) else app({(x) => x + 2}) end

class L11C1 is L11T[U16]
  new create() => None

class L11C2 is L11T[U8]
  new create() => None

primitive L11Run
  fun apply(env: Env) =>
    env.out.print(
      "literal-identity-lambda-in-iftype-branches-first-class-cannot-run: " +
      L11C2.g()(1).string() + " " + L11C1.g()(1).string())

trait L12T[A: (Stringable val & Real[A] val)]
  fun app(f: {(U8): String} val): String => f(200)
  fun g(): String =>
    app({(y) => (A.from[U8](y) + A.from[U8](y)).string()})

class val L12C is L12T[U8]
  new val create() => None

class val L12D is L12T[U64]
  new val create() => None

primitive L12Run
  fun apply(env: Env) =>
    env.out.print(
      "literal-identity-lambda-naming-trait-type-parameter-is-generic: " +
      L12C.g() + " " + L12D.g())

trait L13T
  fun app(f: {(U64): U64} val): {(U64): U64} val => f
  fun g(): {(U64): U64} val => app({(x) => x + 1})

class val L13C is L13T
  new val create() => None

class val L13D is L13T
  new val create() => None

primitive L13Run
  fun apply(env: Env) =>
    env.out.print(
      "literal-identity-lambda-typed-by-argument-shared-by-implementers: " +
      (L13C.g() is L13D.g()).string() + " " +
      (L13C.g() is L13C.g()).string())

trait L14T
  fun g(): {(): U8} val => {(): U8 => 3}

class val L14C is L14T
  new val create() => None

class val L14D is L14T
  new val create() => None

primitive L14Run
  fun apply(env: Env) =>
    let t: L14T val = L14C
    env.out.print(
      "literal-identity-lambda-typed-by-result-shared-by-implementers: " +
      (L14C.g() is L14D.g()).string() + " " +
      (L14C.g() is t.g()).string() + " " + (L14C.g() is L14C.g()).string())

trait L15T
  fun app(f: {(U64): U64} val): U64 => f(1)
  fun g(x: U64): U64 => app({(y) => x + y})

class val L15C is L15T
  new val create() => None

class val L15D is L15T
  new val create() => None

primitive L15Run
  fun apply(env: Env) =>
    env.out.print(
      "literal-identity-lambda-with-implicit-capture-new-object-per-call: " +
      L15C.g(10).string() + " " + L15D.g(20).string())

trait L22T
  fun g(): {(U64): U64} val =>
    let f: {(U64): U64} val = {(x) => x}
    f

class L22C1 is L22T
class L22C2 is L22T

primitive L22Run
  fun apply(env: Env) =>
    env.out.print(
      "literal-identity-trait-lambda-bound-to-local-shared: " +
      (L22C1.g() is L22C2.g()).string() + " " +
      (L22C1.g() is L22C1.g()).string())

trait L23T
  fun g(): {(U64): U64} val ? =>
    let a = [as {(U64): U64} val: {(x) => x}]
    a(0)?

class L23C1 is L23T
class L23C2 is L23T

primitive L23Run
  fun apply(env: Env) =>
    try
      env.out.print(
        "literal-identity-trait-lambda-in-array-literal-shared: " +
        (L23C1.g()? is L23C2.g()?).string() + " " +
        (L23C1.g()? is L23C1.g()?).string())
    end

trait L24T
  fun g(): {(U64): U64} val =>
    let t: ({(U64): U64} val, U8) = ({(x) => x}, 1)
    t._1

class L24C1 is L24T
class L24C2 is L24T

primitive L24Run
  fun apply(env: Env) =>
    env.out.print(
      "literal-identity-trait-lambda-in-tuple-shared: " +
      (L24C1.g() is L24C2.g()).string() + " " +
      (L24C1.g() is L24C1.g()).string())

trait L25T
  fun g(): {(U64): U64} val => {(x) => x}

class L25C1 is L25T
class L25C2 is L25T

primitive L25Run
  fun apply(env: Env) =>
    env.out.print(
      "literal-identity-trait-lambda-returned-directly-shared: " +
      (L25C1.g() is L25C2.g()).string() + " " +
      (L25C1.g() is L25C1.g()).string())
