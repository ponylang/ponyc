trait T001T
  fun name(): String => "T"
  fun m(): T001T val =>
    let s: String = name()
    object val is T001T fun name(): String => "in " + s end
class T001C is T001T
  fun name(): String => "C"
primitive T001Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-annotated-capture-at-each-level",
      T001C.m().name() + "|" + T001C.m().m().name())

trait T002T[A: Any val]
  fun get(): (U64 | None) => None
  fun m(): T002T[Array[A] val] ref =>
    let a = [get()]
    object ref is T002T[Array[A] val]
      fun size(): USize => a.size()
    end
  fun size(): USize => 0
class T002C is T002T[U8]
  new create() => None
  fun get(): U64 => 1
primitive T002Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-array-capture-element-type-at-each-level",
      T002C.m().size().string() + " " + T002C.m().m().size().string())

primitive T006Name
  fun apply[X](x: X): String =>
    iftype X <: U64 then "u64" else "other" end

trait T006T[A: Any val]
  fun get(): (U64 | None) => None
  fun label(): String => "leaf"
  fun m(): T006T[Array[A] val] val =>
    let v = get()
    object val is T006T[Array[A] val]
      fun label(): String => T006Name[(U64 | None)](v) + "/" + T006Name(v)
    end

class val T006C is T006T[U8]
  new val create() => None
  fun get(): U64 => 1

primitive T006Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-capture-typed-by-trait-growing",
      T006C.m().label())

trait T007T
  fun get(): (U64 | None) => None
  fun m(): T007T ref =>
    let a = [get()]
    object ref is T007U
      fun get(): U64 => 1
      fun size(): USize => a.size()
    end
  fun size(): USize => 0
trait T007U is T007T
  fun n(): String => "u"
class T007C is T007T
  fun get(): U64 => 7
primitive T007Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-capture-typed-by-trait-in-literal-of-subtrait",
      T007C.m().size().string() + " " + T007C.m().m().size().string() + " " + T007C.m().m().m().size().string())

trait T008T
  fun get(): (U64 | None) => None
  fun m(): T008T ref =>
    let a = [get()]
    object ref is T008T
      fun get(): U64 => 1
      fun size(): USize => a.size()
    end
  fun size(): USize => 0
class T008C is T008T
primitive T008Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-capture-typed-by-trait-in-literal-of-trait",
      T008C.m().size().string() + " " + T008C.m().m().size().string() + " " + T008C.m().m().m().size().string())

primitive T009Name
  fun apply[X](x: X): String =>
    iftype X <: U64 then "u64" else "other" end
trait T009U[B: Any val]
  fun n(): String => "u"
trait T009T[A: Any val]
  fun get(): (U64 | None) => None
  fun m(): T009U[Array[A] val] val =>
    let v = get()
    object val is T009U[Array[A] val] fun n(): String => T009Name(v) end
class val T009C is T009T[U8]
  new val create() => None
  fun get(): U64 => 1
primitive T009Run
  fun apply(env: Env) => _P(env,
    "trait-literal-capture-typed-by-trait-not-providing-class",
    T009C.m().n())

primitive T010Name
  fun apply[X](x: X): String =>
    iftype X <: U64 then "u64" else "other" end

trait T010T[A: Any val]
  fun get(): (U64 | None) => None
  fun label(): String => "leaf"
  fun m(): T010T[A] val =>
    let v = get()
    object val is T010T[A]
      fun label(): String => T010Name[(U64 | None)](v) + "/" + T010Name(v)
    end

class val T010C is T010T[U8]
  new val create() => None
  fun get(): U64 => 1

primitive T010Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-capture-typed-by-trait-same-argument",
      T010C.m().label())

primitive T011Name
  fun apply[X](x: X): String =>
    iftype X <: U64 then "u64" else "other" end
trait T011U[B: Any val]
  fun n(): String => "u"
trait T011T
  fun get(): (U64 | None) => None
  fun m(): T011U[U8] val =>
    let v = get()
    object val is T011U[U8] fun n(): String => T011Name(v) end
class val T011C is T011T
  new val create() => None
  fun get(): U64 => 1
primitive T011Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-capture-typed-by-trait-with-class-override",
      T011C.m().n())

trait T012T0
  fun name(): String => "t0"
  fun val fa(): T012T2 val =>
    let me = recover val [this] end
    object val is T012T2
      fun name(): String => "a" + try me(0)?.name() else "" end
    end
trait T012S is T012T0
  fun name(): String => "s"
  fun val mk(): T012S val => object val is T012S end
trait T012T2
  fun name(): String => "t2"
class val T012C is T012S
  new val create() => None
primitive T012Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-captured-array-of-this-in-subtrait-literal",
      T012C.fa().name() + " " + T012C.mk().fa().name() + " " + T012C.mk().mk().fa().name())

primitive T013Name
  fun apply[X](x: X): String =>
    iftype X <: U64 then "u64" else "other" end

trait T013T
  fun get(): (U64 | None) => None
  fun label(): String => "leaf"
  fun val m(): T013T val =>
    let me = this
    object val is T013T
      fun get(): U64 => 2
      fun label(): String => T013Name(me.get())
    end

class val T013C is T013T
  new val create() => None
  fun get(): U64 => 1

primitive T013Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-captured-this-typed-by-trait",
      T013C.m().label() + "|" + T013C.m().m().label())

primitive T014Name
  fun apply[X](x: X): String =>
    iftype X <: U64 then "u64" else "other" end
interface val T014S
  fun s014(): String
trait T014T
  fun get(): (U64 | None) => None
  fun m(): T014S =>
    let v = get()
    object val fun s014(): String => T014Name(v) end
class T014C is T014T
  fun get(): U64 => 1
class T014D is T014T
primitive T014Run
  fun apply(env: Env) => _P(env,
    "trait-literal-captured-value-typed-by-trait-in-each-inheritor",
    T014C.m().s014() + "|" + T014D.m().s014())

trait T015T[A: Any val]
  fun get(): (U64 | None) => None
  fun m(): T015T[Array[A] val] ref =>
    let a: Array[(U64 | None)] = [get()]
    object ref is T015T[Array[A] val]
      fun size(): USize => a.size()
    end
  fun size(): USize => 0
class T015C is T015T[U8]
  new create() => None
  fun get(): U64 => 1
primitive T015Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-captures-array-of-overridden-method-result",
      T015C.m().size().string() + " " + T015C.m().m().size().string())

trait T016T
  fun name(): String => "T"
  fun val m(): T016T val =>
    let f = {()(me = this): String => me.name()} val
    object val is T016T
      fun name(): String => "inner of " + f()
    end
primitive T016Run
  fun apply(env: Env) =>
    let o = object val is T016T fun name(): String => "O" end
    _P(env,
      "trait-literal-captures-inferred-lambda-capturing-this-object-literal",
      o.m().m().m().name())

trait T017T
  fun name(): String => "T"
  fun val m(): T017T val =>
    let me = this
    object val is T017T
      fun name(): String => "inner of " + me.name()
    end
primitive T017Run
  fun apply(env: Env) =>
    let t: T017T val = object val is T017T
      fun name(): String => "lit"
    end
    _P(env,
      "trait-literal-captures-inferred-this-from-literal-typed-as-trait",
      t.m().name()); _P(env,
      "trait-literal-captures-inferred-this-from-literal-typed-as-trait",
      t.m().m().name()); _P(env,
      "trait-literal-captures-inferred-this-from-literal-typed-as-trait",
      t.m().m().m().name())

trait T018T
  fun name(): String => "T"
  fun val m(): T018T val =>
    let me = this
    object val is T018T
      fun name(): String => "inner of " + me.name()
    end
primitive T018Run
  fun apply(env: Env) =>
    let o = object val is T018T fun name(): String => "O" end
    _P(env,
      "trait-literal-captures-inferred-this-from-object-literal",
      o.m().name()); _P(env,
      "trait-literal-captures-inferred-this-from-object-literal",
      o.m().m().name())

trait T019T
  fun name(): String => "T"
  fun val m(): T019T val =>
    let pair = (this, U8(1))
    object val is T019T
      fun name(): String => "inner of " + pair._1.name()
    end
primitive T019Run
  fun apply(env: Env) =>
    let o = object val is T019T fun name(): String => "O" end
    _P(env,
      "trait-literal-captures-inferred-tuple-holding-this-object-literal",
      o.m().m().name())

trait T020T[A: Any val]
  fun n(): String => "n"
  fun m(): T020T[Array[A] val] val =>
    let f = {(): USize => Array[A].size() + 1}
    object val is T020T[Array[A] val]
      fun n(): String => f().string()
    end
primitive T020K
  fun mk(): T020T[U8] val => object val is T020T[U8] end
primitive T020Run
  fun apply(env: Env) => _P(env,
    "trait-literal-captures-lambda-at-each-growing-level",
    T020K.mk().m().m().m().n())

trait T021T
  fun name(): String => "T"
  fun m(x: U8): T021T val => object val is T021T fun name(): String => x.string() end
class T021C is T021T
primitive T021Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-captures-method-parameter-chained",
      T021C.m(1).name() + T021C.m(1).m(2).name() + T021C.m(1).m(2).m(3).name())

interface T022Getter
  fun get(): U8
  fun twice(): U8
trait T022T
  fun n(): U8
  fun make(): T022Getter val =>
    let x: U8 = n()
    object val is T022Getter
      fun get(): U8 => x
      fun twice(): U8 => {(x: U8): U8 => x * 2}(get())
    end
class T022C is T022T
  fun n(): U8 => 21
primitive T022Run
  fun apply(env: Env) => _P(env,
    "trait-literal-captures-name-a-nested-lambda-also-declares",
    T022C.make().twice().string())

trait T023T
  fun name(): String => "T"
  fun val m(): T023T val =>
    let me: T023T val = this
    object val is T023T
      fun name(): String => "inner of " + me.name()
    end
primitive T023C is T023T
  fun name(): String => "C"
primitive T023Run
  fun apply(env: Env) => _P(env,
    "trait-literal-captures-this-in-annotated-local",
    T023C.m().name()); _P(env,
    "trait-literal-captures-this-in-annotated-local",
    T023C.m().m().name())

trait T024T0
  fun name(): String => "t0"
  fun val fa(): T024T1 val =>
    let me = recover val [this] end
    object val is T024T1
      fun name(): String => "a" + try me(0)?.name() else "" end
    end
trait T024T1
  fun name(): String => "t1"
  fun val fa(): T024T2 val =>
    let me = recover val [this] end
    object val is T024T2
      fun name(): String => "a" + try me(0)?.name() else "" end
    end
trait T024T2
  fun name(): String => "t2"
class val T024C is T024T0
  new val create() => None
primitive T024Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-captures-this-in-array-two-levels",
      T024C.fa().fa().name())

trait T025T0
  fun name(): String => "t0"
  fun val fa(): T025T2 val =>
    let me = recover val [this] end
    object val is T025T2
      fun name(): String => "a" + try me(0)?.name() else "" end
    end
trait T025S is T025T0
  fun name(): String => "s"
trait T025T2
  fun name(): String => "t2"
class val T025C is T025S
  new val create() => None
primitive T025Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-captures-this-in-array-via-sub-trait",
      T025C.fa().name())

trait T026T
  fun name(): String => "T"
  fun val m(): T026T val =>
    let me = this
    object val is T026T
      fun name(): String => "inner of " + me.name()
    end
primitive T026C is T026T
  fun name(): String => "C"
primitive T026Run
  fun apply(env: Env) => _P(env,
    "trait-literal-captures-this-one-deep-from-primitive",
    T026C.m().name())

trait T027T
  fun name(): String => "T"
  fun val m(): T027T val =>
    let me = this
    object val is T027T
      fun name(): String => "inner of " + me.name()
    end
class val T027C is T027T
  new val create() => None
  fun name(): String => "C"
primitive T027Run
  fun apply(env: Env) => _P(env,
    "trait-literal-captures-this-three-deep-from-class",
    T027C.m().m().m().name())

trait T028T
  fun name(): String => "T"
  fun val m(): T028T val =>
    let me = this
    object val is T028T
      fun name(): String => "inner of " + me.name()
    end
primitive T028C is T028T
  fun name(): String => "C"
primitive T028Run
  fun apply(env: Env) => _P(env,
    "trait-literal-captures-this-two-deep-from-primitive",
    T028C.m().name()); _P(env,
    "trait-literal-captures-this-two-deep-from-primitive",
    T028C.m().m().name())

trait T029T
  fun name(): String => "T"
  fun val m(): T029T val =>
    let me: T029T val = this
    object val is T029T
      fun name(): String => "inner of " + me.name()
    end
primitive T029Run
  fun apply(env: Env) =>
    let t: T029T val = object val is T029T
      fun name(): String => "lit"
    end
    _P(env,
      "trait-literal-captures-this-typed-as-trait-from-object-literal",
      t.m().name()); _P(env,
      "trait-literal-captures-this-typed-as-trait-from-object-literal",
      t.m().m().name()); _P(env,
      "trait-literal-captures-this-typed-as-trait-from-object-literal",
      t.m().m().m().name())

trait T030T
  fun name(): String => "T"
  fun val m(): T030T val =>
    let me: T030T val = this
    object val is T030T
      fun name(): String => "inner of " + me.name()
    end
class val T030C is T030T
  new val create() => None
  fun name(): String => "C"
primitive T030Run
  fun apply(env: Env) => _P(env,
    "trait-literal-captures-this-typed-as-trait-in-class-three-levels",
    T030C.m().m().m().name())

trait T031T
  fun name(): String => "T"
  fun val m(): T031T val =>
    let me: T031T val = this
    object val is T031T
      fun name(): String => "inner of " + me.name()
    end
primitive T031C is T031T
  fun name(): String => "C"
primitive T031Run
  fun apply(env: Env) => _P(env,
    "trait-literal-captures-this-typed-as-trait-in-primitive",
    T031C.m().name())

trait T032T
  fun name(): String => "T"
  fun val m(): T032T val =>
    let f: {(): String} val = {()(me = this): String => me.name()} val
    object val is T032T
      fun name(): String => "inner of " + f()
    end
primitive T032C is T032T
  fun name(): String => "C"
primitive T032Run
  fun apply(env: Env) => _P(env,
    "trait-literal-captures-typed-lambda-capturing-this-in-primitive",
    T032C.m().name()); _P(env,
    "trait-literal-captures-typed-lambda-capturing-this-in-primitive",
    T032C.m().m().name()); _P(env,
    "trait-literal-captures-typed-lambda-capturing-this-in-primitive",
    T032C.m().m().m().name())

trait T033T
  fun name(): String => "T"
  fun val m(): T033T val =>
    let pair: (T033T val, U8) = (this, U8(1))
    object val is T033T
      fun name(): String => "inner of " + pair._1.name()
    end
primitive T033C is T033T
  fun name(): String => "C"
primitive T033Run
  fun apply(env: Env) => _P(env,
    "trait-literal-captures-typed-tuple-holding-this-in-primitive",
    T033C.m().name()); _P(env,
    "trait-literal-captures-typed-tuple-holding-this-in-primitive",
    T033C.m().m().name())

trait T034Src[A: Any val]
  fun val get(): A
  fun val pairwith[Z: Any val](z: Z): T034Src[(A, Z)] val =>
    let a: A = get()
    object val is T034Src[(A, Z)]
      fun val get(): (A, Z) => (a, z)
    end
primitive T034Run
  fun apply(env: Env) =>
    let c: T034Src[U8] val = object val is T034Src[U8]
      fun val get(): U8 => 7
    end
    (let x, let y) = c.pairwith[String]("s").get()
    _P(env,
      "trait-literal-captures-value-and-grows-tuple-type-argument",
      x.string() + y)

trait T043T[A: Any val]
  fun n(): String => "n"
  fun m(): T043T[A] val =>
    let f: String = "x"
    object val is T043T[A]
      fun n(): String => f
    end
class val T043C is T043T[U8]
  new val create() => None
primitive T043Run
  fun apply(env: Env) => _P(env,
    "trait-literal-generic-literal-captures-string",
    T043C.m().n() + " " + T043C.m().m().m().n())

trait T048T[A: Any val]
  fun n(): String => "n"
  fun m(): T048T[Array[A] val] val =>
    let f: {(): USize} val = {(): USize => Array[A].size() + 1}
    object val is T048T[Array[A] val]
      fun n(): String => f().string()
    end
class val T048C is T048T[U8]
  new val create() => None
primitive T048Run
  fun apply(env: Env) => _P(env,
    "trait-literal-growing-literal-captures-annotated-lambda",
    T048C.m().n() + " " + T048C.m().m().m().n())

trait T049T[A: Any val]
  fun n(): String => "n"
  fun m(): T049T[Array[A] val] val =>
    let f = {(): USize => Array[A].size() + 1}
    object val is T049T[Array[A] val]
      fun n(): String => f().string()
    end
class val T049C is T049T[U8]
  new val create() => None
primitive T049Run
  fun apply(env: Env) => _P(env,
    "trait-literal-growing-literal-captures-lambda",
    T049C.m().n() + " " + T049C.m().m().m().n())

trait T050T[A: Any val]
  fun n(): String => "n"
  fun m(): T050T[Array[A] val] val =>
    let s: String val = "w"
    let g = object val fun w(): String => s + Array[A].size().string() end
    object val is T050T[Array[A] val]
      fun n(): String => g.w()
    end
class val T050C is T050T[U8]
  new val create() => None
primitive T050Run
  fun apply(env: Env) => _P(env,
    "trait-literal-growing-literal-captures-object-literal",
    T050C.m().n() + " " + T050C.m().m().m().n())

interface val T076N
  fun n076(): String
trait T076T[A: Any val]
  fun m(): T076N =>
    let f = {(): USize => Array[A].size() + 1}
    object val is T076N
      fun n076(): String => f().string()
    end
class val T076C is T076T[U8]
  new val create() => None
primitive T076Run
  fun apply(env: Env) => _P(env,
    "trait-literal-interface-literal-captures-lambda-using-type-param",
    T076C.m().n076())

trait T079Foo
  fun g(): U8 ?
  fun f(): U8 =>
    let me = this
    let h = {()(me): U8 ? => me.g()?}
    try h()? else 0 end
class T079C is T079Foo
  new create() => None
  fun g(): U8 => 7
primitive T079Run
  fun apply(env: Env) => _P(env,
    "trait-literal-lambda-capture-name-this-alias-in-box-default",
    T079C.f().string())

primitive T080Name
  fun apply[X](x: X): String =>
    iftype X <: U64 then "u64" else "other" end

trait T080T[A: Any val]
  fun get(): (U64 | None) => None
  fun label(): String => "leaf"
  fun m(): T080T[Array[A] val] val =>
    object val is T080T[Array[A] val]
      fun label(): String => "L"
    end
  fun lam(p: (U64 | None)): {(): String} val =>
    {()(q = get()): String => T080Name(q) }

class val T080C is T080T[U8]
  new val create() => None
  fun get(): U64 => 1

primitive T080Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-lambda-capture-typed-by-trait",
      T080C.m().label() + T080C.lam(None)())

trait T081Foo
  fun g(): U8 ?
  fun f(): U8 =>
    let h = {()(s = this): U8 ? => s.g()?}
    try h()? else 0 end
class T081C is T081Foo
  new create() => None
  fun g(): U8 => 7
primitive T081Run
  fun apply(env: Env) => _P(env,
    "trait-literal-lambda-capture-value-this-in-box-default",
    T081C.f().string())

trait T082T
  fun name(): String => "T"
  fun val m(): T082T val =>
    let f = {()(me = this): String => me.name()} val
    object val is T082T
      fun name(): String => "inner of " + f()
    end
primitive T082C is T082T
  fun name(): String => "C"
primitive T082Run
  fun apply(env: Env) => _P(env,
    "trait-literal-lambda-captures-this-in-literal-chain",
    T082C.m().name()); _P(env,
    "trait-literal-lambda-captures-this-in-literal-chain",
    T082C.m().m().name()); _P(env,
    "trait-literal-lambda-captures-this-in-literal-chain",
    T082C.m().m().m().name())

trait T096Src[A: Any val]
  fun val get(): A
  fun val map[B: Any val](f: {(A): B} val): T096Src[B] val =>
    let self = this
    object val is T096Src[B]
      fun val get(): B => f(self.get())
    end
primitive T096Run
  fun apply(env: Env) =>
    let n = object val is T096Src[U8] fun val get(): U8 => 20 end
    let s = n.map[U16]({(x: U8): U16 => x.u16() + 1}).map[String]({(y: U16): String => y.string()})
    _P(env,
      "trait-literal-map-chain-captures-inferred-this-inferred-source",
      s.get())

trait T097Src[A: Any val]
  fun val get(): A
  fun val map[B: Any val](f: {(A): B} val): T097Src[B] val =>
    let self = this
    object val is T097Src[B]
      fun val get(): B => f(self.get())
    end
primitive T097Run
  fun apply(env: Env) =>
    let n: T097Src[U8] val = object val is T097Src[U8]
      fun val get(): U8 => 20
    end
    let s = n.map[U16]({(x: U8): U16 => x.u16() + 1}).map[String]({(y: U16): String => y.string()})
    _P(env,
      "trait-literal-map-chain-captures-inferred-this-typed-source",
      s.get())

trait T098Src[A: Any val]
  fun val get(): A
  fun val map[B: Any val](f: {(A): B} val): T098Src[B] val =>
    let self: T098Src[A] val = this
    object val is T098Src[B]
      fun val get(): B => f(self.get())
    end
primitive T098Run
  fun apply(env: Env) =>
    let n: T098Src[U8] val = object val is T098Src[U8]
      fun val get(): U8 => 20
    end
    let s = n.map[U16]({(x: U8): U16 => x.u16() + 1}).map[String]({(y: U16): String => y.string()})
    _P(env,
      "trait-literal-map-chain-captures-this-typed-as-trait",
      s.get())

trait T099Src[A: Any val]
  fun val get(): A
  fun val map[B: Any val](f: {(A): B} val): T099Src[B] val =>
    let self: T099Src[A] val = this
    object val is T099Src[B]
      fun val get(): B => f(self.get())
    end
class val T099Num is T099Src[U8]
  new val create() => None
  fun val get(): U8 => 20
primitive T099Run
  fun apply(env: Env) =>
    let s = T099Num.map[U16]({(x: U8): U16 => x.u16() + 1}).map[String]({(y: U16): String => y.string()})
    _P(env,
      "trait-literal-map-combinator-annotated-self-capture",
      s.get())

trait T100Src[A: Any val]
  fun val get(): A
  fun val map[B: Any val](f: {(A): B} val): T100Src[B] val =>
    let self = this
    object val is T100Src[B]
      fun val get(): B => f(self.get())
    end
class val T100Num is T100Src[U8]
  new val create() => None
  fun val get(): U8 => 20
primitive T100Run
  fun apply(env: Env) =>
    let s = T100Num.map[U16]({(x: U8): U16 => x.u16() + 1}).map[String]({(y: U16): String => y.string()})
    _P(env,
      "trait-literal-map-combinator-inferred-self-capture",
      s.get())

trait T105T
  fun name(): String => "T"
  fun m(x: U8): T105U val => object val is T105U fun name(): String => "u" + x.string() end
trait T105U
  fun name(): String => "U"
  fun k(y: U8): T105T val => object val is T105T fun name(): String => "t" + y.string() end
class T105C is T105T
primitive T105Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-mutual-trait-literals-with-value-captures",
      T105C.m(1).name() + T105C.m(1).k(2).name() + T105C.m(1).k(2).m(3).name())

trait T111T0
  fun fa(): T111T1 ref =>
    object ref is T111T1
      fun get(): U64 => 1
    end
trait T111T1
  fun get(): (U64 | None) => None
  fun fa(): T111T2 ref =>
    var a = [get()]
    let b = [get()]
    a = b
    object ref is T111T2
      fun name(): String => a.size().string()
    end
trait T111T2
  fun name(): String => "t2"
class T111C is T111T0
primitive T111Run
  fun apply(env: Env) => _P(env,
    "trait-literal-nested-literal-assigns-local-then-captures-it",
    T111C.fa().fa().name())

trait T113T
  fun n(): String => "n"
  fun m(): T113T val =>
    let f = {(): USize => 1}
    object val is T113T
      fun n(): String => f().string()
    end
class val T113C is T113T
  new val create() => None
primitive T113Run
  fun apply(env: Env) => _P(env,
    "trait-literal-non-generic-literal-captures-lambda",
    T113C.m().n() + " " + T113C.m().m().m().n())

trait T120T[A: Any val]
  fun label(): String => "leaf"
  fun m(p: U64): T120T[Array[A] val] val =>
    object val is T120T[Array[A] val]
      fun label(): String => p.string()
    end

class val T120C is T120T[U8]
  new val create() => None

primitive T120Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-parameter-capture-at-each-level",
      T120C.m(1).label() + T120C.m(2).m(3).label())

trait T139T[A: Any val]
  fun n(): String => "n"
  fun m(): T139T[A] val =>
    let f: {(): USize} val = {(): USize => Array[A].size() + 1}
    object val is T139T[A]
      fun n(): String => f().string()
    end
class val T139C is T139T[U8]
  new val create() => None
primitive T139Run
  fun apply(env: Env) => _P(env,
    "trait-literal-same-type-literal-captures-annotated-lambda",
    T139C.m().n() + " " + T139C.m().m().m().n())

trait T140T[A: Any val]
  fun n(): String => "n"
  fun m(): T140T[A] val =>
    let f = {(): USize => Array[A].size() + 1}
    object val is T140T[A]
      fun n(): String => f().string()
    end
class val T140C is T140T[U8]
  new val create() => None
primitive T140Run
  fun apply(env: Env) => _P(env,
    "trait-literal-same-type-literal-captures-inferred-lambda",
    T140C.m().n() + " " + T140C.m().m().m().n())

primitive T145Name
  fun apply[X](x: X): String =>
    iftype X <: U64 then "u64" else "other" end
trait T145T0
  fun get(): (U64 | None) => None
  fun lab(): String => "t0"
  fun mk(): T145T0 val =>
    let v = get()
    object val is T145T0
      fun lab(): String => T145Name(v)
    end
trait T145S is T145T0
  fun get(): U64 => 1
  fun mk2(): T145T0 val => mk()
trait T145M
  fun mm(): T145S val => object val is T145S end
class val T145C is T145M
  new val create() => None
primitive T145Run
  fun apply(env: Env) =>
    _P(env,
      "trait-literal-subtrait-captures-base-trait-type",
      T145C.mm().mk().lab() + "|" + T145C.mm().mk2().lab())

trait T153T
  fun name(): String => "T"
  fun val m(): T153T val =>
    let pair = (this, U8(1))
    object val is T153T
      fun name(): String => "inner of " + pair._1.name()
    end
primitive T153C is T153T
  fun name(): String => "C"
primitive T153Run
  fun apply(env: Env) => _P(env,
    "trait-literal-tuple-capture-of-this-at-each-level",
    T153C.m().name()); _P(env,
    "trait-literal-tuple-capture-of-this-at-each-level",
    T153C.m().m().name())

trait T160T[A: Any val]
  fun n(): String => "n"
  fun m(): (T160T[A] val, T160T[Array[A] val] val) =>
    let s: String = "k"
    (object val is T160T[A] end, object val is T160T[Array[A] val] fun n(): String => s end)
class val T160C is T160T[U8]
  new val create() => None
primitive T160Run
  fun apply(env: Env) =>
    (let a, let b) = T160C.m()
    (let c, let d) = b.m()
    _P(env,
      "trait-literal-two-literals-one-method-annotated-capture",
      a.n() + b.n() + c.n() + d.n())

trait T161T[A: Any val]
  fun n(): String => "n"
  fun m(): (T161T[A] val, T161T[Array[A] val] val) =>
    let s = n()
    (object val is T161T[A] end, object val is T161T[Array[A] val] fun n(): String => s end)
class val T161C is T161T[U8]
  new val create() => None
primitive T161Run
  fun apply(env: Env) =>
    (let a, let b) = T161C.m()
    (let c, let d) = b.m()
    _P(env,
      "trait-literal-two-literals-one-method-inferred-capture",
      a.n() + b.n() + c.n() + d.n())
