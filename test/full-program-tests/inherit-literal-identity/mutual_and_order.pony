trait L16M

trait L16T0
  fun val fa(): L16T1 val => object val is (L16T1 & L16M) end

trait L16T1
  fun val fb(): L16T2 val => object val is L16T2 end

trait L16T2

class val L16C is L16T0
  new val create() => None

class val L16D is L16T0
  new val create() => None

primitive L16Run
  fun apply(env: Env) =>
    env.out.print(
      "literal-identity-literal-from-intersection-literal-same-per-class: " +
      (L16C.fa().fb() is L16D.fa().fb()).string())

// Do not reorder: L17Run, L17C, and L17D must be declared before L17M and
// L17T0-L17T2.
primitive L17Run
  fun apply(env: Env) =>
    env.out.print(
      "literal-identity-literal-via-intersection-literal-class-first: " +
      (L17C.fa().fb() is L17D.fa().fb()).string())

class val L17C is L17T0
  new val create() => None

class val L17D is L17T0
  new val create() => None

trait L17M

trait L17T0
  fun val fa(): L17T1 val => object val is (L17T1 & L17M) end

trait L17T1
  fun val fb(): L17T2 val => object val is L17T2 end

trait L17T2

trait L18T1[A: Any val]
  fun n(): String => "T1"
  fun f1(): L18T2[A] val => object val is L18T2[A] end

trait L18T2[A: Any val]
  fun n(): String => "T2"
  fun f2(): L18T1[A] val => object val is L18T1[A] end

class val L18C is L18T1[U8]
  new val create() => None

primitive L18Run
  fun apply(env: Env) =>
    env.out.print(
      "literal-identity-mutual-trait-literals-same-at-each-depth: " +
      (L18C.f1() is L18C.f1().f2().f1()).string() + " " +
      (L18C.f1().f2() is L18C.f1().f2().f1().f2()).string())

// Do not reorder: L19C (L19T1) must be declared before L19D (L19T2).
trait L19T1[A: Any val]
  fun n(): String => "T1"
  fun f1(): L19T2[A] val => object val is L19T2[A] end

trait L19T2[A: Any val]
  fun n(): String => "T2"
  fun f2(): L19T1[A] val => object val is L19T1[A] end

class val L19C is L19T1[U8]
  new val create() => None

class val L19D is L19T2[U8]
  new val create() => None

primitive L19Run
  fun apply(env: Env) =>
    env.out.print(
      "literal-identity-mutual-trait-literals-t1-implementer-first: " +
      (L19C.f1() is L19D.f2().f1()).string() + " " +
      (L19D.f2() is L19C.f1().f2()).string())

// Do not reorder: L20D (L20T2) must be declared before L20C (L20T1).
trait L20T1[A: Any val]
  fun n(): String => "T1"
  fun f1(): L20T2[A] val => object val is L20T2[A] end

trait L20T2[A: Any val]
  fun n(): String => "T2"
  fun f2(): L20T1[A] val => object val is L20T1[A] end

class val L20D is L20T2[U8]
  new val create() => None

class val L20C is L20T1[U8]
  new val create() => None

primitive L20Run
  fun apply(env: Env) =>
    env.out.print(
      "literal-identity-mutual-trait-literals-t2-implementer-first: " +
      (L20C.f1() is L20D.f2().f1()).string() + " " +
      (L20D.f2() is L20C.f1().f2()).string())

interface val L21G
  fun g(): String

class L21K[A: Any val]
  new create() => None
  fun m(): L21G =>
    object val
      fun g(): String =>
        let v: Any val = U8(1)
        match v | let a: A => "match" else "no" end
    end

primitive L21Run
  fun apply(env: Env) =>
    env.out.print(
      "literal-identity-object-literal-matches-on-class-type-param: " +
      L21K[U8].m().g() + " " + L21K[String].m().g())

// Do not reorder: L26T.b must be declared after L26T.a.
trait L26T
  fun val a(): L26T val => object val is L26T fun name(): String => "A" end
  fun name(): String => "T"
  fun val b(): L26T val => object val is L26T fun name(): String => "B" end

class val L26C is L26T
  new val create() => None

primitive L26Run
  fun apply(env: Env) =>
    let x = L26C.a().a().b()
    let y = L26C.a().b()
    let z = L26C.a().a().b().b()
    env.out.print(
      "literal-identity-trait-literal-from-method-declared-later: " +
      x.name() + " " + (x is y).string() + " " + (y is z).string() + " " +
      (x is z).string())

trait L27U
  fun get(): String => "base"
  fun h[B: Any val](b: B): L27U val =>
    object val is L27U
      fun get(): String => iftype B <: U8 then "u8" else "o" end
    end

primitive L27P is L27U

primitive L27Run
  fun apply(env: Env) =>
    let t2 = L27P.h[String]("s")
    env.out.print(
      "literal-identity-trait-literal-iftype-on-method-type-argument: " +
      t2.get() + " " + t2.h[U8](1).get() + " " + L27P.h[U8](1).get())

trait L28U
  fun v(): String => "base"
  fun h[B: Stringable val](b: B): L28U val =>
    object val is L28U
      fun v(): String =>
        iftype B <: String then "String:" + b else "other:" + b.string() end
    end

primitive L28P is L28U

primitive L28Run
  fun apply(env: Env) =>
    let t2 = L28P.h[String]("s")
    env.out.print(
      "literal-identity-trait-literal-uses-method-type-argument-value: " +
      t2.v() + " " + t2.h[U64](0x41414141).v())

// Do not reorder: L29T.b must be declared before L29T.a.
trait L29T
  fun name(): String => "T"
  fun val b(): L29T val => object val is L29T fun name(): String => "B" end
  fun val a(): L29T val => object val is L29T fun name(): String => "A" end

class val L29C is L29T
  new val create() => None

primitive L29Run
  fun apply(env: Env) =>
    let x = L29C.a().a().b()
    let y = L29C.a().b()
    let z = L29C.a().a().b().b()
    env.out.print(
      "literal-identity-trait-literals-same-type-b-declared-before-a: " +
      x.name() + " " + (x is y).string() + " " + (y is z).string() + " " +
      (x is z).string())
