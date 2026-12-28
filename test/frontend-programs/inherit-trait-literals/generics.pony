trait T036T[A0: Any val, A1: Any val, A2: Any val]
  fun name(): String => "t"
  fun f0(): T036T[U8, A1, A2] val => object val is T036T[U8, A1, A2] end
  fun f1(): T036T[A0, U8, A2] val => object val is T036T[A0, U8, A2] end
  fun f2(): T036T[A0, A1, U8] val => object val is T036T[A0, A1, U8] end
primitive T036Run
  fun apply(env: Env) =>
    let o = object val is T036T[U16, U16, U16] end
    _P(env,
      "trait-literal-chain-replacing-each-type-argument",
      o.f0().f1().f2().f0().name())

trait T038P[A: Any val]
  fun name(): String => "p"
  fun val c0(): T038P[A] val =>
    let me = this
    object val is T038P[A]
      fun name(): String => "c0(" + me.name() + ")"
    end
  fun val c1(): T038P[A] val =>
    let me = this
    object val is T038P[A]
      fun name(): String => "c1(" + me.name() + ")"
    end
  fun val c2(): T038P[A] val =>
    let me = this
    object val is T038P[A]
      fun name(): String => "c2(" + me.name() + ")"
    end
class val T038C is T038P[U8]
  new val create() => None
primitive T038Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-chained-literals-capturing-this-generic-trait",
      T038C.c0().c1().c0().name())

trait T039T[A0: Any val, A1: Any val, A2: Any val, A3: Any val, A4: Any val, A5: Any val, A6: Any val, A7: Any val]
  fun name(): String => "t"
  fun f0(): T039T[U8, A1, A2, A3, A4, A5, A6, A7] val => object val is T039T[U8, A1, A2, A3, A4, A5, A6, A7] end
  fun f1(): T039T[A0, U8, A2, A3, A4, A5, A6, A7] val => object val is T039T[A0, U8, A2, A3, A4, A5, A6, A7] end
  fun f2(): T039T[A0, A1, U8, A3, A4, A5, A6, A7] val => object val is T039T[A0, A1, U8, A3, A4, A5, A6, A7] end
  fun f3(): T039T[A0, A1, A2, U8, A4, A5, A6, A7] val => object val is T039T[A0, A1, A2, U8, A4, A5, A6, A7] end
  fun f4(): T039T[A0, A1, A2, A3, U8, A5, A6, A7] val => object val is T039T[A0, A1, A2, A3, U8, A5, A6, A7] end
  fun f5(): T039T[A0, A1, A2, A3, A4, U8, A6, A7] val => object val is T039T[A0, A1, A2, A3, A4, U8, A6, A7] end
  fun f6(): T039T[A0, A1, A2, A3, A4, A5, U8, A7] val => object val is T039T[A0, A1, A2, A3, A4, A5, U8, A7] end
  fun f7(): T039T[A0, A1, A2, A3, A4, A5, A6, U8] val => object val is T039T[A0, A1, A2, A3, A4, A5, A6, U8] end
class val T039C is T039T[U16, U16, U16, U16, U16, U16, U16, U16]
  new val create() => None
primitive T039Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-eight-type-arguments-rewritten",
      T039C.f0().f1().name())

trait T040T[A0: Any val, A1: Any val, A2: Any val, A3: Any val, A4: Any val]
  fun name(): String => "t"
  fun f0(): T040T[U8, A1, A2, A3, A4] val => object val is T040T[U8, A1, A2, A3, A4] end
  fun f1(): T040T[A0, U8, A2, A3, A4] val => object val is T040T[A0, U8, A2, A3, A4] end
  fun f2(): T040T[A0, A1, U8, A3, A4] val => object val is T040T[A0, A1, U8, A3, A4] end
  fun f3(): T040T[A0, A1, A2, U8, A4] val => object val is T040T[A0, A1, A2, U8, A4] end
  fun f4(): T040T[A0, A1, A2, A3, U8] val => object val is T040T[A0, A1, A2, A3, U8] end
class val T040C is T040T[U16, U16, U16, U16, U16]
  new val create() => None
primitive T040Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-five-type-arguments-rewritten",
      T040C.f0().f1().name())

trait T041T[A0: Any val, A1: Any val, A2: Any val, A3: Any val]
  fun name(): String => "t"
  fun f0(): T041T[U8, A1, A2, A3] val => object val is T041T[U8, A1, A2, A3] end
  fun f1(): T041T[A0, U8, A2, A3] val => object val is T041T[A0, U8, A2, A3] end
  fun f2(): T041T[A0, A1, U8, A3] val => object val is T041T[A0, A1, U8, A3] end
  fun f3(): T041T[A0, A1, A2, U8] val => object val is T041T[A0, A1, A2, U8] end
class val T041C is T041T[U16, U16, U16, U16]
  new val create() => None
primitive T041Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-four-type-arguments-rewritten",
      T041C.f0().f1().name())

trait T042T[A: Any val]
  fun n(): String => "n"
  fun m(): T042T[Array[A] val] val => object val is T042T[Array[A] val] end
class val T042G[A: Any val] is T042T[A]
  new val create() => None
  fun m(): T042T[Array[A] val] val => T042G[Array[A] val]
  fun n(): String => "G"
class val T042H is T042T[U8]
  new val create() => None
primitive T042Run
  fun apply(env: Env) => _P(env,
    "trait-literal-generic-class-overrides-growing-method",
    T042G[U8].m().m().n() + T042H.n())

trait T044T[A: Any val]
  fun n(): String => "T"
  fun m(): T044U[A] val => object val is T044U[A] end
trait T044U[A: Any val]
  fun n(): String => "U"
  fun k(): T044T[A] val => object val is T044T[A] end
class T044C is T044T[U8]
primitive T044Run
  fun apply(env: Env) => _P(env,
    "trait-literal-generic-traits-build-each-other-from-class",
    T044C.m().k().m().n())

trait T052T[A: Any val]
  fun n(): String => "n"
  fun m(): T052T[Array[A] val] val => object val is T052T[Array[A] val] end
class val T052G[B: Any val] is T052T[B]
  new val create() => None
primitive T052Run
  fun apply(env: Env) => _P(env,
    "trait-literal-growing-literal-from-generic-class-called",
    T052G[U8].m().m().m().n())

trait T053T[A: Any val]
  fun n(): String => "n"
  fun m(): T053T[Array[A] val] val => object val is T053T[Array[A] val] end
class T053G[B: Any val] is T053T[B]
  new create() => None
primitive T053Run
  fun apply(env: Env) => _P(env,
    "trait-literal-growing-literal-from-generic-class-called-twice",
    T053G[U8].m().m().n())

trait T054T[A: Any val]
  fun n(): String => "n"
  fun m(): T054T[Array[A] val] val => object val is T054T[Array[A] val] end
class val T054G[B: Any val] is T054T[B]
  new val create() => None
primitive T054Run
  fun apply(env: Env) => _P(env,
    "trait-literal-growing-literal-in-generic-class-not-called",
    T054G[U8].n())

trait T055T[A: Any val]
  fun n(): String => "n"
  fun m(): T055T[Array[A] val] val => object val is T055T[Array[A] val] end
class T055G[B: Any val] is T055T[B]
  new create() => None
primitive T055Run
  fun apply(env: Env) => _P(env,
    "trait-literal-growing-literal-in-generic-ref-class-uncalled",
    T055G[U8].n())

trait T060T[A: Any val]
  fun n(): String => "n"
  fun m(): T060T[Array[A] val] val => object val is T060T[Array[A] val] end
primitive T060P
  fun f[B: Any val](): T060T[B] val => object val is T060T[B] end
primitive T060Run
  fun apply(env: Env) => _P(env,
    "trait-literal-growing-type-arg-from-generic-method-literal",
    T060P.f[U8]().m().m().n())

trait T061T[A: Any val]
  fun n(): String => "n"
  fun m(): T061T[Array[A] val] val => object val is T061T[Array[A] val] end
primitive T061Run
  fun apply(env: Env) =>
    let t: T061T[U8] val = object val is T061T[U8] end
    _P(env,
      "trait-literal-growing-type-arg-from-main-literal",
      t.m().m().n())

trait T062T[A: Any val]
  fun n(): String => "n"
  fun m(): T062T[Array[A] val] val => object val is T062T[Array[A] val] end
primitive T062P
  fun f(): T062T[Array[U8] val] val => object val is T062T[Array[U8] val] end
primitive T062Run
  fun apply(env: Env) => _P(env,
    "trait-literal-growing-type-arg-from-primitive-literal",
    T062P.f().m().m().m().n())

// Do not reorder: T063P and T063Run must stay before T063T.
primitive T063P
  fun f(): T063T[Array[U8] val] val => object val is T063T[Array[U8] val] end
primitive T063Run
  fun apply(env: Env) => _P(env,
    "trait-literal-growing-type-arg-trait-declared-last",
    T063P.f().m().m().m().n())
trait T063T[A: Any val]
  fun n(): String => "n"
  fun m(): T063T[Array[A] val] val => object val is T063T[Array[A] val] end

trait T065T[A: Any val]
  fun n(): String => "n"
  fun m(): String => iftype A <: Stringable val then (object val is T065T[Array[A] val] end).n() else "other" end
class val T065C is T065T[U8]
  new val create() => None
class val T065D is T065T[Array[U8] val]
  new val create() => None
primitive T065Run
  fun apply(env: Env) => _P(env,
    "trait-literal-growing-type-in-iftype-branch-class-providers",
    T065C.m() + " " + T065D.m())

trait T066T[A: Any val]
  fun n(): String => "n"
  fun m(): String => iftype A <: Stringable val then (object val is T066T[Array[A] val] end).n() else "other" end
class val T066Q[B: Any val] is T066T[(B | None)]
  new val create() => None
primitive T066Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-growing-type-in-iftype-generic-class-provider",
      T066Q[U8].m())
    _P(env,
      "trait-literal-growing-type-in-iftype-generic-class-provider",
      T066Q[Array[U8] val].m())

trait T072T[A: Any val, B: Any val]
  fun g(): String => "T"
  fun m(): T072T[A, String] val =>
    object val is T072T[A, String]
      fun g(): String => iftype B <: Bool then "bool" else "other" end
    end
class T072C is T072T[U8, Bool]
primitive T072Run
  fun apply(env: Env) => _P(env,
    "trait-literal-iftype-on-type-parameter-replaced-at-next-level",
    T072C.m().g() + " " + T072C.m().m().g())

// Do not reorder: T077M, T077T0, T077T1 must stay before T077Run and T077C.
primitive T077Name
  fun apply[X](x: X): String => iftype X <: T077M val then "M" else "notM" end
trait val T077M
trait T077T0
  fun val fa(): T077T1 val => object val is (T077T1 & T077M) end
trait T077T1
  fun val g(): String => T077Name(this)
primitive T077Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-intersection-iftype-on-this-classes-last",
      T077C.fa().g())
class val T077C is T077T0
  new val create() => None

trait T101Src[T0: Any val]
  fun val get(): T0
  fun val map[B: Any val](f: {(T0): B} val): T101Src[B] val =>
    let self: T101Src[T0] val = this
    object val is T101Src[B]
      fun val get(): B => f(self.get())
    end
class val T101Num is T101Src[U8]
  new val create() => None
  fun val get(): U8 => 20
primitive T101Run
  fun apply(env: Env) =>
    let s = T101Num.map[U16]({(x: U8): U16 => x.u16() + 1}).map[String]({(y: U16): String => y.string()})
    _P(env,
      "trait-literal-map-combinator-renamed-trait-type-parameter",
      s.get())

interface val T102G
  fun g102(): String
trait T102T[A: Any val]
  fun m(): T102G =>
    object val
      fun g102(): String =>
        let v: Any val = U8(1)
        match v | let a: A => "match" else "no" end
    end
class T102C is T102T[U8]
  new create() => None
class T102D is T102T[String]
  new create() => None
primitive T102Run
  fun apply(env: Env) => _P(env,
    "trait-literal-match-on-type-parameter-providing-local-interface",
    T102C.m().g102() + " " + T102D.m().g102())

trait T103T[A: Any val]
  fun m(): Stringable val =>
    object val
      fun string(): String iso^ =>
        let v: Any val = U8(1)
        match v | let a: A => "match".clone() else "no".clone() end
    end
class T103C is T103T[U8]
  new create() => None
class T103D is T103T[String]
  new create() => None
primitive T103Run
  fun apply(env: Env) => _P(env,
    "trait-literal-match-on-type-parameter-providing-stringable",
    T103C.m().string() + " " + T103D.m().string())

trait T104Src[A: Any val]
  fun val get(): A
  fun val pairwith[Z: Any val](z: Z): T104Src[(A, Z)] val =>
    let a: A = get()
    object val is T104Src[(A, Z)]
      fun val get(): (A, Z) => (a, z)
    end
class val T104C is T104Src[U8]
  new val create() => None
  fun val get(): U8 => 7
primitive T104Run
  fun apply(env: Env) =>
    (let x, let y) = T104C.pairwith[String]("s").get()
    _P(env,
      "trait-literal-method-type-parameter-in-growing-literal",
      x.string() + y)

trait T108T[A: Any val]
  fun depth(): USize =>
    iftype A <: U8 then
      // wrap once: only reachable when A is U8
      let u: T108U[Array[A] val] = object ref is T108U[Array[A] val] end
      1 + u.go()
    else
      0
    end

trait T108U[B: Any val]
  fun go(): USize =>
    let t: T108T[B] = object ref is T108T[B] end
    t.depth()

class T108C is T108T[U8]

primitive T108Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-mutually-recursive-traits-guarded-by-iftype",
      T108C.depth().string())

interface val T109Scored
  fun score(): U64
interface val T109Ranked
  fun rank(): U64
primitive T109S is (T109Scored & T109Ranked)
  fun score(): U64 => 1
  fun rank(): U64 => 2
trait val T109Group[A, C, D, E]
  fun check(a: A, c: C, d: D, e: E): U64 =>
    iftype (A, C, D, E) <: (C, T109Scored, E, T109Ranked) then
      a.score() + c.score() + d.rank() + e.rank()
    else
      10
    end
trait T109M
  fun mk[B: Any val, F: Any val](): T109Group[B, F, F, B] val => object val is T109Group[B, F, F, B] end
primitive T109P is T109M
primitive T109Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-narrowing-with-repeated-type-arguments",
      T109P.mk[T109S, T109S]().check(T109S, T109S, T109S, T109S).string() + " " + T109P.mk[U8, T109S]().check(1, T109S, T109S, 2).string())

trait T112U[B: Any val]
  fun n(): String => "u"
trait T112T[A: Any val]
  fun m(): T112U[Array[A] val] val => object val is T112U[Array[A] val] end
primitive T112Run
  fun apply(env: Env) =>
    let o = object val is T112T[U8] end
    _P(env,
      "trait-literal-nested-type-arg-inherited-by-object-literal",
      o.m().n())

trait T114T
  fun n(): String => "n"
  fun m(): T114T val => object val is T114T end
primitive T114K
  fun mk(): T114T val => object val is T114T fun n(): String => "k" end
primitive T114Run
  fun apply(env: Env) => _P(env,
    "trait-literal-non-generic-self-literal-after-overriding-literal",
    T114K.mk().m().m().n())

trait T122T[A: Any val]
  fun n(): String => iftype A <: U8 then "u8" else "other" end
  fun m(): T122T[Array[A] val] val => object val is T122T[Array[A] val] end
primitive T122Run
  fun apply(env: Env) =>
    let o = object val is T122T[U8] end
    _P(env,
      "trait-literal-polymorphic-recursion-iftype-on-each-level",
      o.n() + " " + o.m().n() + " " + o.m().m().n())

trait T123T[A: Any val]
  fun lvl(): String =>
    iftype A <: U8 then "0"
    elseif A <: Array[U8] val then "1"
    elseif A <: Array[Array[U8] val] val then "2"
    else "3+" end
  fun m(): T123T[Array[A] val] val => object val is T123T[Array[A] val] end
primitive T123Run
  fun apply(env: Env) =>
    let o = object val is T123T[U8] end
    _P(env,
      "trait-literal-polymorphic-recursion-iftype-reports-depth",
      o.lvl() + o.m().lvl() + o.m().m().lvl() + o.m().m().m().lvl())

interface val T132Getter[X: Any val]
  fun val get132(): X
trait T132Src[T0: Any val]
  fun val get132(): T0
  fun val map[Z: Any val](f: {(T0): Z} val): T132Getter[Z] val =>
    let self: T132Src[T0] val = this
    object val is T132Getter[Z]
      fun val get132(): Z => f(self.get132())
    end
class val T132Num is T132Src[U8]
  new val create() => None
  fun val get132(): U8 => 20
primitive T132Run
  fun apply(env: Env) => _P(env,
    "trait-literal-provides-interface-on-method-type-param",
    T132Num.map[String]({(x: U8): String => (x + 1).string()}).get132())

trait T135T[A: Any val]
  fun g(): String => "T"
  fun m(): T135T[Array[U8] val] val =>
    object val is T135T[Array[U8] val]
      fun g(): String => iftype A <: U8 then "u8" else "other" end
    end
class T135C is T135T[U8]
primitive T135Run
  fun apply(env: Env) => _P(env,
    "trait-literal-reads-enclosing-type-parameter-at-each-level",
    T135C.m().g() + " " + T135C.m().m().g() + " " + T135C.m().m().m().g())

trait T136T[A: Any val]
  fun n(): String => iftype A <: U8 then "u8" else "other" end
  fun m(): T136T[Array[A] val] val => object val is T136T[Array[A] val] end
class val T136C is T136T[U8]
  new val create() => None
  fun m(): T136T[Array[U8] val] val => object val is T136T[Array[U8] val] end
primitive T136Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-recursion-from-class-override-iftype-per-level",
      T136C.n() + " " + T136C.m().n() + " " + T136C.m().m().n())

primitive T138P0
primitive T138P1
primitive T138P2
primitive T138P3
primitive T138P4
primitive T138P5
trait T138T[A0: Any val, A1: Any val, A2: Any val, A3: Any val, A4: Any val, A5: Any val]
  fun name(): String => "t"
  fun rot(): T138T[A1, A2, A3, A4, A5, A0] val => object val is T138T[A1, A2, A3, A4, A5, A0] end
class T138C is T138T[T138P0, T138P1, T138P2, T138P3, T138P4, T138P5]
  new create() => None
primitive T138Run
  fun apply(env: Env) => _P(env,
    "trait-literal-rotates-six-type-arguments",
    T138C.rot().rot().name())

trait T141T[A: Any val]
  fun name(): String => "T"
  fun mk(): T141T[A] val => object val is T141T[A] end
class T141C is T141T[U8]
  new create() => None
class T141G[B: Any val] is T141T[B]
  new create() => None
primitive T141Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-same-type-literal-chained-from-class-and-generic",
      T141C.mk().mk().name())
    _P(env,
      "trait-literal-same-type-literal-chained-from-class-and-generic",
      T141G[String].mk().mk().name())

trait T142T[A: Any val]
  fun m(a: A): T142T[A] val => object val is T142T[A] end
  fun n(): String => "n"
class T142C is T142T[U8]
class T142D[B: Any val] is T142T[B]
primitive T142Run
  fun apply(env: Env) => _P(env,
    "trait-literal-same-type-literal-from-class-and-generic-class",
    T142C.m(1).n()); _P(env,
    "trait-literal-same-type-literal-from-class-and-generic-class",
    T142D[String].m("x").n())

trait T147T[A1, A2]
  fun swp(): T147T[A2, A1] val => object is T147T[A2, A1] end
  fun name(): String => "t"
class T147C is T147T[U8, U16]
  new create() => None
primitive T147Run
  fun apply(env: Env) => _P(env,
    "trait-literal-swaps-two-type-arguments",
    T147C.swp().swp().name())

trait T148T[A0: Any val, A1: Any val, A2: Any val]
  fun name(): String => "t"
  fun f0(): T148T[U8, A1, A2] val => object val is T148T[U8, A1, A2] end
  fun f1(): T148T[A0, U8, A2] val => object val is T148T[A0, U8, A2] end
  fun f2(): T148T[A0, A1, U8] val => object val is T148T[A0, A1, U8] end
class val T148C is T148T[U16, U16, U16]
  new val create() => None
primitive T148Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-three-type-arguments-rewritten",
      T148C.f0().f1().name())

interface T149T[A0: Any val, A1: Any val, A2: Any val]
  fun name(): String => "t"
  fun f0(): T149T[U8, A1, A2] val => object val is T149T[U8, A1, A2] end
  fun f1(): T149T[A0, U8, A2] val => object val is T149T[A0, U8, A2] end
  fun f2(): T149T[A0, A1, U8] val => object val is T149T[A0, A1, U8] end
class val T149C is T149T[U16, U16, U16]
  new val create() => None
primitive T149Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-three-type-arguments-rewritten-interface",
      T149C.f0().f1().name())

type T162L is (None | Array[T162L] val)
trait T162T[A]
  fun f(): U64 =>
    let o = object val
      fun g(): (A | None) => None
    end
    1
class T162C is T162T[T162L]
primitive T162Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-type-argument-is-recursive-alias",
      T162C.f().string())

primitive T171Run
  fun apply(env: Env) => _P(env,
    "trait-literal-unused-lambda-in-inherited-generic-method",
    T171C.f[U8](1))

trait T171T[A: Stringable val]
  fun f[B: Stringable val](b: B): String =>
    let h: T171Helper = T171Helper
    let l = {(x: A): String => x.string()}
    h.name() + b.string()

primitive T171Helper
  fun name(): String => "h"

class T171C is T171T[String]

primitive T172X
  new create() => None
  fun s(): String => "x"
trait T172T
  fun f[A: T172X val](): String =>
    let g = {(): String => A.create().s()}
    g()
  fun k[A: T172X val](): String =>
    object
      fun k(): String => A.create().s()
    end.k()
  fun n[A: T172X val](): String =>
    let g = {(): String => iftype A <: T172X val then A.create().s() else "o" end}
    g()
class T172C is T172T
  new create() => None
primitive T172Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-uses-method-type-parameter-as-value",
      T172C.f[T172X]())
    _P(env,
      "trait-literal-uses-method-type-parameter-as-value",
      T172C.k[T172X]())
    _P(env,
      "trait-literal-uses-method-type-parameter-as-value",
      T172C.n[T172X]())

trait T174T[A: Any val]
  fun n(): String => "n"
  fun m(): T174T[Array[A] val] val => object val is T174T[Array[A] val] end
  fun p(): T174T[Array[A] val] val => object val is T174T[Array[A] val] end
class val T174G[A: Any val] is T174T[A]
  new val create() => None
  fun m(): T174T[Array[A] val] val => T174G[Array[A] val]
  fun n(): String => "G"
primitive T174Run
  fun apply(env: Env) => _P(env,
    "trait-literal-uses-trait-method-not-generic-class-override",
    T174G[U8].p().m().n())

trait T175Src[T0: Any val]
  fun val get(): T0
  fun val wrap(f: {(T0): T0} val): T175Src[T0] val =>
    let self: T175Src[T0] val = this
    object val is T175Src[T0]
      fun val get(): T0 => f(self.get())
    end
class val T175Num is T175Src[U8]
  new val create() => None
  fun val get(): U8 => 20
primitive T175Run
  fun apply(env: Env) => _P(env,
    "trait-literal-wrap-same-type-argument-annotated-self",
    T175Num.wrap({(x: U8): U8 => x + 1}).get().string())
