primitive IT01P
  fun f[A: Any val](x: U8 = IT01P.g[U8]()): U8 => x
  fun g[A: Any val](y: U8 = IT01P.f[U8](7)): U8 => y
primitive IT01Run
  fun apply(out: _SyncOut) => out.push("default-argument-supplied-by-call-with-type-arguments", IT01P.g[U8]().string())

trait IT03T1[X: Stringable val]
  fun f[A: X](a: A): X
  fun h[A: Stringable val, B: Array[A] val](b: B): USize

trait IT03T2[Y: Stringable val] is IT03T1[Y]

trait IT03T3[A: Stringable val] is IT03T2[A]

class IT03C[A: Stringable val] is IT03T3[A]
  fun f[B: A](b: B): A => b
  fun h[Q: Stringable val, R: Array[Q] val](r: R): USize => r.size()

primitive IT03Run
  fun apply(out: _SyncOut) =>
    let t: IT03T1[String] = IT03C[String]
    if t.f[String]("x") != "x" then out.exit("inherited-abstract-generic-method-through-trait-chain", 1); return end
    if t.h[U8, Array[U8] val]([as U8: 1; 2]) != 2 then out.exit("inherited-abstract-generic-method-through-trait-chain", 2); return end
    let t3: IT03T3[String] = IT03C[String]
    if t3.f[String]("y") != "y" then out.exit("inherited-abstract-generic-method-through-trait-chain", 3); return end
    out.push("inherited-abstract-generic-method-through-trait-chain", "ok")

trait tag IT04Recv
  be got[R: Stringable val](r: R, out: IT04Out) => out.check(r.string())

actor IT04Out
  let _collector: _Collector
  new create(collector: _Collector) => _collector = collector
  be check(s: String) => _collector.record(0, "inherited-method-typeparam-behaviour", s)

actor IT04Holder[R: Any val] is IT04Recv

primitive IT04Run
  fun apply(collector: _Collector) =>
    IT04Holder[None].got[U8](5, IT04Out(collector))

trait IT05Declares
  fun show[T: Stringable val](t: T): String

trait IT05Defines is IT05Declares
  fun show[T: Stringable val](t: T): String => "<" + t.string() + ">"

class IT05Both[T: Any val] is IT05Defines

primitive IT05Make[T: Any val]
  fun apply(): IT05Declares val =>
    object is IT05Defines end

primitive IT05Run
  fun apply(out: _SyncOut) =>
    if IT05Both[None].show[U8](5) != "<5>" then
      out.exit("inherited-method-typeparam-body-from-subtrait", 1); return
    end
    if IT05Make[None]().show[U16](6) != "<6>" then
      out.exit("inherited-method-typeparam-body-from-subtrait", 2); return
    end
    out.push("inherited-method-typeparam-body-from-subtrait", "ok")

trait IT06T
  fun tag g[R: Stringable val](r: R): String => r.string()
  fun tag f[R: Stringable val](r: R): String =>
    let h = this~g[U8]()
    let k = this~g[R]()
    h(1) + k(r) + this.g[U16](2) + g[R](r)

primitive IT06Maker
  fun make[R: Any val](): IT06T val =>
    object val is IT06T end

class IT06C[R: Any val] is IT06T

primitive IT06Run
  fun apply(out: _SyncOut) =>
    if IT06Maker.make[String]().f[U32](7) != "1727" then out.exit("inherited-method-typeparam-calls-other-generic-method", 1); return end
    if IT06C[String].f[U32](8) != "1828" then out.exit("inherited-method-typeparam-calls-other-generic-method", 2); return end
    out.push("inherited-method-typeparam-calls-other-generic-method", "ok")

trait IT07T
  fun f[X: Stringable val](x: X): U8 => 0
  fun f[X: Stringable val](x: X): U8 iftype X <: U32 val => 1

class IT07Same is IT07T
  fun f[X: Stringable val](x: X): U8 iftype X <: U32 val => 21

class IT07Renamed is IT07T
  fun f[Y: Stringable val](x: Y): U8 iftype Y <: U32 val => 22

primitive IT07Run
  fun apply(out: _SyncOut) =>
    if IT07Same.f[U32](1) != 21 then out.exit("inherited-method-typeparam-capability-guard-override", 1); return end
    if IT07Same.f[String]("a") != 0 then out.exit("inherited-method-typeparam-capability-guard-override", 2); return end
    if IT07Renamed.f[U32](1) != 22 then out.exit("inherited-method-typeparam-capability-guard-override", 3); return end
    if IT07Renamed.f[String]("a") != 0 then out.exit("inherited-method-typeparam-capability-guard-override", 4); return end
    out.push("inherited-method-typeparam-capability-guard-override", "ok")

trait IT08Root
  fun tag wrap[T: Stringable val](t: T): String => "<" + t.string() + ">"

trait IT08Left is IT08Root
trait IT08Right is IT08Root

class IT08Both[T: Any val] is (IT08Left & IT08Right)

class IT08RootAndLeft[T: Any val] is (IT08Root & IT08Left)

primitive IT08Run
  fun apply(out: _SyncOut) =>
    if IT08Both[None].wrap[U8](3) != "<3>" then
      out.exit("inherited-method-typeparam-diamond", 1); return
    end
    if IT08RootAndLeft[None].wrap[U8](4) != "<4>" then
      out.exit("inherited-method-typeparam-diamond", 2); return
    end
    out.push("inherited-method-typeparam-diamond", "ok")

trait IT09Declares[X: Stringable val]
  fun show[T: Stringable val](t: T, x: X): String

trait IT09Defines[Y: Stringable val] is IT09Declares[Y]
  fun show[T: Stringable val](t: T, x: Y): String =>
    iftype T <: U8 then
      let u: T = t
      (u + 1).string() + x.string()
    else
      t.string() + x.string()
    end

trait IT09DeclaresPair
  fun pair[S: Stringable val, T: Stringable val](s: S, t: T): String

trait IT09DefinesPair is IT09DeclaresPair
  fun pair[S: Stringable val, T: Stringable val](s: S, t: T): String =>
    iftype T <: U8 then
      let u: T = t
      s.string() + (u + 1).string()
    else
      s.string() + t.string()
    end

class IT09C[Z: Stringable val] is (IT09Defines[Z] & IT09DefinesPair)

class IT09D[T: Stringable val] is IT09Defines[T]

primitive IT09Make[Z: Stringable val]
  fun apply(): IT09Declares[Z] val =>
    object val is IT09Defines[Z] end

primitive IT09Run
  fun apply(out: _SyncOut) =>
    if IT09C[String].show[U8](5, "a") != "6a" then out.exit("inherited-method-typeparam-graft-narrowing", 1); return end
    if IT09C[String].show[U16](5, "b") != "5b" then out.exit("inherited-method-typeparam-graft-narrowing", 2); return end
    if IT09Make[String]().show[U8](7, "c") != "8c" then out.exit("inherited-method-typeparam-graft-narrowing", 3); return end
    if IT09Make[String]().show[U16](7, "d") != "7d" then out.exit("inherited-method-typeparam-graft-narrowing", 4); return end
    if IT09C[String].pair[String, U8]("s", 5) != "s6" then out.exit("inherited-method-typeparam-graft-narrowing", 5); return end
    if IT09C[String].pair[U8, U16](1, 5) != "15" then out.exit("inherited-method-typeparam-graft-narrowing", 6); return end
    if IT09D[String].show[U8](5, "e") != "6e" then out.exit("inherited-method-typeparam-graft-narrowing", 7); return end
    if IT09D[String].show[U16](5, "f") != "5f" then out.exit("inherited-method-typeparam-graft-narrowing", 8); return end
    out.push("inherited-method-typeparam-graft-narrowing", "ok")

interface IT10Box[R: Any val]
  fun get_it10(): R

trait IT10Mapper
  fun lift[R: Any val](r: R): {(): R} val =>
    {(): R => r}

  fun boxed[R: Any val](r: R): IT10Box[R] val =>
    object val is IT10Box[R]
      fun get_it10(): R => r
    end

class IT10Holder[R: Any val] is IT10Mapper

primitive IT10Run
  fun apply(out: _SyncOut) =>
    let h = IT10Holder[String]
    if h.lift[U8](3)() != 3 then
      out.exit("inherited-method-typeparam-in-lambda-and-object-literal", 1); return
    end
    if h.boxed[U16](4).get_it10() != 4 then
      out.exit("inherited-method-typeparam-in-lambda-and-object-literal", 2); return
    end
    out.push("inherited-method-typeparam-in-lambda-and-object-literal", "ok")

interface val IT11Labeled
  fun label_it11(): U64

primitive IT11Label is IT11Labeled
  fun label_it11(): U64 => 20

trait IT11Group[A: Any val]
  fun check[B: IT11Labeled](arg: A, item: B): U64 => item.label_it11()

primitive IT11Combined[B: Any val] is IT11Group[B]

primitive IT11Run
  fun apply(out: _SyncOut) =>
    if IT11Combined[None].check[IT11Label](None, IT11Label) != 20 then
      out.exit("inherited-method-typeparam-name-collision", 1); return
    end
    out.push("inherited-method-typeparam-name-collision", "ok")

trait IT13Body
  fun g[A: Any val](a: A): String =>
    iftype A <: Stringable val then
      let s: A = a
      s.string()
    else
      "?"
    end

trait IT13Guard
  fun f[X: Any val](x: X): String => "default"
  fun f[X: Any val](x: X): String iftype X <: Stringable val =>
    "spec " + x.string()

primitive IT13Plain

primitive IT13Run
  fun apply(out: _SyncOut) =>
    let b = object val is IT13Body end
    if b.g[U8](2) != "2" then out.exit("inherited-method-typeparam-narrowing-in-object-literal", 1); return end
    if b.g[IT13Plain](IT13Plain) != "?" then out.exit("inherited-method-typeparam-narrowing-in-object-literal", 2); return end
    let g = object val is IT13Guard end
    if g.f[U8](3) != "spec 3" then out.exit("inherited-method-typeparam-narrowing-in-object-literal", 3); return end
    if g.f[IT13Plain](IT13Plain) != "default" then out.exit("inherited-method-typeparam-narrowing-in-object-literal", 4); return end
    out.push("inherited-method-typeparam-narrowing-in-object-literal", "ok")

trait IT14T
  fun f(): String =>
    let o = object
      fun g[X: Stringable val](x: X): String => x.string()
    end
    o.g[U32](7)

  fun lambda(): String =>
    let l = {[X: Stringable val](x: X): String => x.string()}
    l[U8](8)

  fun behaviour(): String =>
    let o = object
      be g[X: Stringable val](x: X) => None
      fun tag h[X: Stringable val](x: X): String => x.string()
    end
    o.h[U8](9)

  fun constructor(): String =>
    let o = object
      new make[X: Stringable val](x: X) => None
      fun tag h(): String => "10"
    end
    o.h()

class IT14C[X: Stringable val] is IT14T

primitive IT14Run
  fun apply(out: _SyncOut) =>
    if IT14C[String].f() != "7" then out.exit("inherited-method-typeparam-nested-generic-method", 1); return end
    if IT14C[String].lambda() != "8" then out.exit("inherited-method-typeparam-nested-generic-method", 2); return end
    if IT14C[String].behaviour() != "9" then out.exit("inherited-method-typeparam-nested-generic-method", 3); return end
    if IT14C[String].constructor() != "10" then out.exit("inherited-method-typeparam-nested-generic-method", 4); return end
    out.push("inherited-method-typeparam-nested-generic-method", "ok")

trait IT15T
  fun f[X: Any val](x: X): U8 => 0
  fun f[X: Any val](x: X): U8 iftype X <: U32 val => 1

primitive IT15Maker
  fun make[R: Any val](): IT15T =>
    object ref is IT15T
      fun f[X: Any val](x: X): U8 iftype R <: U32 val => 9
    end

primitive IT15Run
  fun apply(out: _SyncOut) =>
    if IT15Maker.make[String]().f[U32](1) != 1 then out.exit("inherited-method-typeparam-object-literal-guard", 1); return end
    if IT15Maker.make[U32]().f[String]("a") != 9 then out.exit("inherited-method-typeparam-object-literal-guard", 2); return end
    out.push("inherited-method-typeparam-object-literal-guard", "ok")

trait IT16Inner
  fun pick[A: Stringable val](a: A): String => a.string()

primitive IT16P
  fun make[A: Stringable val](x: A): IT16Inner val =>
    object val is IT16Inner end

trait IT16Outer
  fun make[A: Stringable val](x: A): IT16Inner val =>
    object val is IT16Inner end

class IT16C is IT16Outer

trait IT16Keep[X: Any val]
  fun held(): X
  fun keep[R: Any val](r: R): (X, R) => (held(), r)

primitive IT16Maker
  fun make[R: Any val](r: R): IT16Keep[R] val =>
    object val is IT16Keep[R]
      fun held(): R => r
    end

trait IT16Wraps
  fun wrap[R: Any val](r: R): IT16Keep[R] val =>
    object val is IT16Keep[R]
      fun held(): R => r
    end

class IT16Wrapper is IT16Wraps

primitive IT16Run
  fun apply(out: _SyncOut) =>
    if IT16P.make[U8](1).pick[String]("p") != "p" then out.exit("inherited-method-typeparam-object-literal-in-generic-method", 1); return end
    if IT16C.make[U8](1).pick[String]("c") != "c" then out.exit("inherited-method-typeparam-object-literal-in-generic-method", 2); return end
    (let a, let b) = IT16Maker.make[U8](1).keep[String]("x")
    if (a != 1) or (b != "x") then out.exit("inherited-method-typeparam-object-literal-in-generic-method", 3); return end
    (let c, let d) = IT16Wrapper.wrap[U16](2).keep[U32](3)
    if (c != 2) or (d != 3) then out.exit("inherited-method-typeparam-object-literal-in-generic-method", 4); return end
    out.push("inherited-method-typeparam-object-literal-in-generic-method", "ok")

trait IT17T
  fun f[A: Any val, B: Any val](a: A, b: B): U8 => 0
  fun f[A: Any val, B: Any val](a: A, b: B): U8 iftype A <: U32 val => 1

trait IT17U
  fun g[A: Any val, B: Any val](a: A, b: B): U8 => 0
  fun g[A: Any val, B: Any val](a: A, b: B): U8
    iftype A <: U32 val and B <: U8 val => 1

trait IT17V[X: Any val]
  fun h(): U8 => 0
  fun h(): U8 iftype X <: U32 val or X <: U16 val => 1

class IT17C is IT17T
  fun f[B: Any val, A: Any val](a: B, b: A): U8 iftype A <: U32 val => 2

class IT17D is IT17U
  fun g[A: Any val, B: Any val](a: A, b: B): U8
    iftype B <: U8 val and A <: U32 val => 2

class IT17E[X: Any val] is IT17V[X]
  fun h(): U8 iftype X <: U16 val or X <: U32 val => 2

class IT17F is IT17U
  fun g[A: Any val, B: Any val](a: A, b: B): U8
    iftype B <: U8 val and A <: U16 val => 3

primitive IT17Run
  fun apply(out: _SyncOut) =>
    if IT17C.f[U32, String](1, "x") != 1 then out.exit("inherited-method-typeparam-override-other-position", 1); return end
    if IT17C.f[String, U32]("x", 1) != 2 then out.exit("inherited-method-typeparam-override-other-position", 2); return end
    let t: IT17T = IT17C
    if t.f[U32, String](1, "x") != 1 then out.exit("inherited-method-typeparam-override-other-position", 3); return end
    if t.f[String, U32]("x", 1) != 2 then out.exit("inherited-method-typeparam-override-other-position", 4); return end
    if IT17D.g[U32, U8](1, 2) != 2 then out.exit("inherited-method-typeparam-override-other-position", 5); return end
    if IT17D.g[U8, U8](1, 2) != 0 then out.exit("inherited-method-typeparam-override-other-position", 6); return end
    let u: IT17U = IT17D
    if u.g[U32, U8](1, 2) != 2 then out.exit("inherited-method-typeparam-override-other-position", 7); return end
    if IT17E[U32].h() != 2 then out.exit("inherited-method-typeparam-override-other-position", 8); return end
    if IT17E[U16].h() != 2 then out.exit("inherited-method-typeparam-override-other-position", 9); return end
    if IT17E[String].h() != 0 then out.exit("inherited-method-typeparam-override-other-position", 10); return end
    let v: IT17V[U32] = IT17E[U32]
    if v.h() != 2 then out.exit("inherited-method-typeparam-override-other-position", 11); return end
    if IT17F.g[U32, U8](1, 2) != 1 then out.exit("inherited-method-typeparam-override-other-position", 12); return end
    if IT17F.g[U16, U8](1, 2) != 3 then out.exit("inherited-method-typeparam-override-other-position", 13); return end
    out.push("inherited-method-typeparam-override-other-position", "ok")

trait IT18Body
  fun pick[B: Any val](b: B): U8 =>
    iftype B <: Comparable[B] val then 1 else 0 end

trait IT18Guard
  fun pick[B: Any val](b: B): U8 => 0
  fun pick[B: Any val](b: B): U8 iftype B <: Comparable[B] val => 1

primitive IT18Plain

primitive IT18P is IT18Body
class IT18C is IT18Guard

primitive IT18Run
  fun apply(out: _SyncOut) =>
    if IT18P.pick[U16](1) != 1 then out.exit("inherited-method-typeparam-self-referential-narrowing", 1); return end
    if IT18P.pick[IT18Plain](IT18Plain) != 0 then out.exit("inherited-method-typeparam-self-referential-narrowing", 2); return end
    if IT18C.pick[U16](1) != 1 then out.exit("inherited-method-typeparam-self-referential-narrowing", 3); return end
    if IT18C.pick[IT18Plain](IT18Plain) != 0 then out.exit("inherited-method-typeparam-self-referential-narrowing", 4); return end
    out.push("inherited-method-typeparam-self-referential-narrowing", "ok")

trait IT19Events[T: Any val]
  fun ref get_event(): T

  fun ref map[R: Any val](f: {(T): R} val): IT19Events[R] =>
    IT19Mapped[T, R](this, f)

class IT19Mapped[T: Any val, R: Any val] is IT19Events[R]
  let _from: IT19Events[T]
  let _f: {(T): R} val

  new create(from: IT19Events[T], f: {(T): R} val) =>
    _from = from
    _f = f

  fun ref get_event(): R =>
    _f(_from.get_event())

class IT19Source is IT19Events[USize]
  fun ref get_event(): USize => 5

primitive IT19Run
  fun apply(out: _SyncOut) =>
    let strings = IT19Source.map[String]({(n: USize): String => n.string()})
    let sizes = strings.map[USize]({(s: String): USize => s.size() + 10})
    if sizes.get_event() != 11 then
      out.exit("inherited-method-typeparam-shadows-class-typeparam", 1); return
    end
    out.push("inherited-method-typeparam-shadows-class-typeparam", "ok")

interface IT20Events[T: Any val]
  fun ref get_event_it20(): T

  fun ref map_it20[R: Any val](f: {(T): R} val): IT20Events[R] =>
    IT20Mapped[T, R](this, f)

class IT20Mapped[T: Any val, R: Any val] is IT20Events[R]
  let _from: IT20Events[T]
  let _f: {(T): R} val

  new create(from: IT20Events[T], f: {(T): R} val) =>
    _from = from
    _f = f

  fun ref get_event_it20(): R =>
    _f(_from.get_event_it20())

class IT20Source is IT20Events[USize]
  fun ref get_event_it20(): USize => 5

primitive IT20Run
  fun apply(out: _SyncOut) =>
    let strings = IT20Source.map_it20[String]({(n: USize): String => n.string()})
    let sizes = strings.map_it20[USize]({(s: String): USize => s.size() + 10})
    if sizes.get_event_it20() != 11 then
      out.exit("inherited-method-typeparam-shadows-class-typeparam-interface", 1); return
    end
    out.push("inherited-method-typeparam-shadows-class-typeparam-interface", "ok")

trait IT21Convert[In: Any val, Out: Any val]
  fun apply(src: In): Out

  fun into[Into: Any val](from: {(Out): Into} val): IT21Convert[In, Into] =>
    IT21Converter[In, Out, Into](this, from)

primitive IT21Converter[In: Any val, Out: Any val, Into: Any val]
  fun apply(conv: IT21Convert[In, Out] box, from: {(Out): Into} val)
    : IT21Convert[In, Into]
  =>
    object is IT21Convert[In, Into]
      fun apply(src: In): Into =>
        from(conv(src))
    end

class IT21Size is IT21Convert[String, USize]
  fun apply(src: String): USize => src.size()

primitive IT21Run
  fun apply(out: _SyncOut) =>
    let doubled = IT21Size.into[USize]({(n: USize): USize => n * 2})
    let tripled = doubled.into[USize]({(n: USize): USize => n * 3})
    if tripled("abcd") != 24 then
      out.exit("inherited-method-typeparam-shadows-object-literal-typeparam", 1); return
    end
    out.push("inherited-method-typeparam-shadows-object-literal-typeparam", "ok")

trait IT22Base[X: Stringable val]
  fun value(): X

  fun describe[B: Stringable val](b: B): String =>
    IT22Describe[X, B](this, b)

primitive IT22Describe[X: Stringable val, B: Stringable val]
  fun apply(base: IT22Base[X] box, b: B): String =>
    b.string() + ":" + base.value().string()

trait IT22Middle[A: Any val, B: Stringable val] is IT22Base[B]

class IT22Impl[A: Any val, B: Stringable val] is IT22Middle[A, B]
  let _b: B

  new create(b: B) =>
    _b = b

  fun value(): B => _b

primitive IT22Run
  fun apply(out: _SyncOut) =>
    let impl = IT22Impl[None, String]("abc")
    if impl.describe[U32](42) != "42:abc" then
      out.exit("inherited-method-typeparam-shadows-through-trait-chain", 1); return
    end
    out.push("inherited-method-typeparam-shadows-through-trait-chain", "ok")

trait IT23T
  fun f[X: Any val](x: X): U8 => 0
  fun f[X: Any val](x: X): U8 iftype X <: U32 val => 1
  fun f[X: Any val](x: X): U8 iftype X <: U16 val => 2

class IT23C is IT23T
  fun f[X: Any val](x: X): U8 iftype X <: U16 val => 22

primitive IT23Run
  fun apply(out: _SyncOut) =>
    if IT23C.f[U32](1) != 1 then out.exit("inherited-method-typeparam-single-specialization-override", 1); return end
    if IT23C.f[U16](1) != 22 then out.exit("inherited-method-typeparam-single-specialization-override", 2); return end
    if IT23C.f[None](None) != 0 then out.exit("inherited-method-typeparam-single-specialization-override", 3); return end
    out.push("inherited-method-typeparam-single-specialization-override", "ok")

trait IT24T
  fun f[X: Any val](x: X): I32 => 0
  fun f[X: Any val](x: X): I32 iftype X <: U32 val => 1

class IT24C is IT24T
  fun f[X: Any val](x: X): I32 => 10
  fun f[X: Any val](x: X): I32 iftype X <: U32 val => 11

class IT24D[X: Any val] is IT24T
  fun f[Y: Any val](y: Y): I32 => 20
  fun f[Y: Any val](y: Y): I32 iftype Y <: U32 val => 21

primitive IT24Run
  fun apply(out: _SyncOut) =>
    if (IT24C.f[U32](1) != 11) or (IT24C.f[None](None) != 10) then
      out.exit("inherited-method-typeparam-specialization-override", 1); return
    end
    if (IT24D[None].f[U32](1) != 21) or (IT24D[None].f[None](None) != 20) then
      out.exit("inherited-method-typeparam-specialization-override", 2); return
    end
    out.push("inherited-method-typeparam-specialization-override", "ok")

trait IT25T
  fun f[X: Any val](x: X): U8 => 0
  fun f[X: Any val](x: X): U8 iftype X <: U32 val => 1
  fun f[X: Any val](x: X): U8 iftype X <: (U32 val | U16 val) => 2

class IT25C is IT25T
  fun f[Y: Any val](x: Y): U8 iftype Y <: (U32 val | U16 val) => 22

interface val IT25Scored
  fun score_it25(): U64

primitive IT25S
  fun score_it25(): U64 => 5

trait IT25Group
  fun check[A: Any val](arg: A): U64 => 10
  fun check[A: Any val](arg: A): U64 iftype A <: IT25Scored => 20

primitive IT25Combined is IT25Group
  fun check[B: Any val](arg: B): U64 iftype B <: IT25Scored => 30

primitive IT25Run
  fun apply(out: _SyncOut) =>
    if IT25C.f[U32](1) != 1 then out.exit("inherited-method-typeparam-specialization-override-renamed", 1); return end
    if IT25C.f[U16](1) != 22 then out.exit("inherited-method-typeparam-specialization-override-renamed", 2); return end
    if IT25C.f[None](None) != 0 then out.exit("inherited-method-typeparam-specialization-override-renamed", 3); return end
    if IT25Combined.check[IT25S](IT25S) != 30 then out.exit("inherited-method-typeparam-specialization-override-renamed", 4); return end
    if IT25Combined.check[U8](1) != 10 then out.exit("inherited-method-typeparam-specialization-override-renamed", 5); return end
    out.push("inherited-method-typeparam-specialization-override-renamed", "ok")

interface val IT26Mk
  new val create()
  fun v_it26(): U8

primitive IT26Seven is IT26Mk
  fun v_it26(): U8 => 7

primitive IT26Eight is IT26Mk
  fun v_it26(): U8 => 8

trait IT26T
  fun make[R: IT26Mk val](): U8 => R.create().v_it26()

class IT26C[R: IT26Mk val] is IT26T

primitive IT26Run
  fun apply(out: _SyncOut) =>
    if IT26C[IT26Eight].make[IT26Seven]() != 7 then out.exit("inherited-method-typeparam-used-as-value", 1); return end
    out.push("inherited-method-typeparam-used-as-value", "ok")

interface IT27I
  fun f_it27[A: Any val](a: A): U8
  fun f_it27[A: Any val](a: A): U8 iftype A <: U32 val

interface val IT27IV
  fun f_it27[A: Any val](a: A): U8
  fun f_it27[A: Any val](a: A): U8 iftype A <: U32 val

interface IT27J
  fun g_it27(): U8

trait IT27T
  fun f_it27[A: Any val](a: A): U8 => 0
  fun f_it27[A: Any val](a: A): U8 iftype A <: U32 val => 1

interface IT27I2
  fun f_it27[A: Any val](a: A): U8 => 10
  fun f_it27[A: Any val](a: A): U8 iftype A <: U32 val => 11

class IT27C is IT27T
  fun g_it27(): U8 => 2

class IT27D[A: Any val] is IT27T

primitive IT27E is IT27I2

primitive IT27Run
  fun apply(out: _SyncOut) =>
    let i: IT27I = IT27C
    if i.f_it27[U32](1) != 1 then out.exit("inherited-specialization-group-structural-subtype", 1); return end
    if i.f_it27[U8](1) != 0 then out.exit("inherited-specialization-group-structural-subtype", 2); return end
    let cj: (IT27T & IT27J) = IT27C
    let i2: IT27I = cj
    if i2.f_it27[U32](1) != 1 then out.exit("inherited-specialization-group-structural-subtype", 3); return end
    let i3: IT27I = IT27D[U32]
    if i3.f_it27[U8](1) != 0 then out.exit("inherited-specialization-group-structural-subtype", 4); return end
    if i3.f_it27[U32](1) != 1 then out.exit("inherited-specialization-group-structural-subtype", 5); return end
    let i4: IT27IV = IT27E
    if i4.f_it27[U32](1) != 11 then out.exit("inherited-specialization-group-structural-subtype", 6); return end
    if i4.f_it27[U8](1) != 10 then out.exit("inherited-specialization-group-structural-subtype", 7); return end
    let i5: IT27IV = object is IT27I2 end
    if i5.f_it27[U32](1) != 11 then out.exit("inherited-specialization-group-structural-subtype", 8); return end
    if i5.f_it27[U8](1) != 10 then out.exit("inherited-specialization-group-structural-subtype", 9); return end
    out.push("inherited-specialization-group-structural-subtype", "ok")

class IT28C[X: Stringable val]
  fun f[A: Stringable val](a: A, x: X, depth: U8): String =>
    if depth > 0 then
      IT28C[A].f[U8](1, a, depth - 1) + x.string()
    else
      x.string()
    end

primitive IT28Run
  fun apply(out: _SyncOut) =>
    out.push("method-type-parameter-as-own-class-type-argument", IT28C[String].f[U32](7, "ok", 1))

interface IT29Events[T: Any val]
  fun ref get_event_it29(): T
  fun ref map_it29[R2: Any val](f: {(T): R2} val): IT29Events[R2]

class IT29Mapped[T: Any val, R: Any val] is IT29Events[R]
  let _from: IT29Events[T]
  let _f: {(T): R} val

  new create(from: IT29Events[T], f: {(T): R} val) =>
    _from = from
    _f = f

  fun ref get_event_it29(): R => _f(_from.get_event_it29())

  fun ref map_it29[R2: Any val](f: {(R): R2} val): IT29Events[R2] =>
    IT29Mapped[R, R2](this, f)

class IT29Source is IT29Events[USize]
  fun ref get_event_it29(): USize => 5
  fun ref map_it29[R2: Any val](f: {(USize): R2} val): IT29Events[R2] =>
    IT29Mapped[USize, R2](this, f)

primitive IT29Run
  fun apply(out: _SyncOut) =>
    let s = IT29Source.map_it29[String]({(n: USize): String => n.string()})
    out.push("method-type-parameter-as-receiver-type-argument", s.map_it29[USize]({(x: String): USize => x.size() + 10}).get_event_it29().string())

class IT30Buf
  let v: U8
  new iso create(v': U8) => v = v'

primitive IT30Run
  fun apply(collector: _Collector) =>
    let b: IT30Buf iso = IT30Buf(7)
    let a = object
      let got: U8 = (if true then let b: U8 = 1; b else 0 end) + (consume b).v
      let own: U8 =
        match (U8(2), U8(3))
        | (let k: U8, let b: U8) => k + (consume b)
        end

      be check() =>
        collector.record(1, "object-literal-actor-consume-beside-same-named-local", ((got.i32() * 10) + own.i32()).string())
    end
    a.check()

class IT31Holder
  var b: Array[U8] iso = recover Array[U8] .> push(7) end

actor IT31Collector
  let _outer: _Collector
  var _code: I32 = 0
  var _count: USize = 0

  new create(outer: _Collector) => _outer = outer

  be add(bit: I32) =>
    _code = _code or bit
    _count = _count + 1
    if _count == 6 then _outer.record(2, "object-literal-actor-consuming-lambda-capture", _code.string()) end

primitive IT31Run
  fun apply(collector: _Collector) =>
    let c = IT31Collector(collector)

    let path = {ref ()(c: IT31Collector = c, h: IT31Holder ref = IT31Holder,
      a: None = (h.b = ((object
        let t: Array[U8] iso = consume h.b

        be go(to: IT31Collector) =>
          if (t.size() == 1) and (try t(0)? == 7 else false end) then
            to.add(1)
          else
            to.add(0)
          end
      end).go(c); recover Array[U8] .> push(8) .> push(9) end); None)) =>
        c.add(if h.b.size() == 2 then 2 else 0 end)}
    path()

    let direct = {ref ()(c: IT31Collector = c,
      b: Array[U8] iso = recover Array[U8] .> push(5) end,
      a: None = (b = ((object
        let t: Array[U8] iso = consume b

        be go(to: IT31Collector) =>
          if (t.size() == 1) and (try t(0)? == 5 else false end) then
            to.add(4)
          else
            to.add(0)
          end
      end).go(c); recover Array[U8] end); None)) =>
        c.add(if b.size() == 0 then 8 else 0 end)}
    direct()

    var s: String val = "outer"
    let no_value = {ref ()(c: IT31Collector = c, s,
      a: None = (s = ((object
        var x: String val = consume s

        be go(to: IT31Collector) =>
          to.add(if x == "outer" then 16 else 0 end)
      end).go(c); "new"); None)) =>
        c.add(if s == "new" then 32 else 0 end)}
    no_value()

primitive IT32P
  fun apply(y: U8, c: Bool): (U8, Bool) =>
    let o =
      object
        let f: U8 = match y | 1 => 2 else 3 end
        let b: Bool = if c then false else true end
      end
    (o.f, o.b)

primitive IT32Run
  fun apply(out: _SyncOut) =>
    (let f, let b) = IT32P(1, true)
    out.push("object-literal-scoped-field-initialisers", f.string() + " " + b.string())

class IT33Runner
  new create(out: _SyncOut) =>
    let f = object ref
      fun apply() =>
        if true then
          return None
        end
    end
    out.push("object-literal-with-return-in-constructor", "ok")

primitive IT33Run
  fun apply(out: _SyncOut) =>
    IT33Runner(out)

class val IT35A
  let n: I32
  new val create(n': I32) => n = n'

class val IT35B
  let n: I32
  new val create(n': I32) => n = n'

trait IT35T
  fun get(): (IT35A | IT35B)

  fun check(): I32 =>
    match \exhaustive\ get()
    | let a: IT35A => a.n
    | let b: IT35B => b.n
    end

class IT35C is IT35T
  new create() => None
  fun get(): (IT35A | IT35B) => IT35A(42)

primitive IT35Run
  fun apply(out: _SyncOut) =>
    out.exit("trait-default-body-match-exhaustive", IT35C.check())

class val IT36R
  let n: I32
  new val create(n': I32) => n = n'

trait IT36T
  fun get(): (IT36R | None)

  fun check(): I32 =>
    var took_arm: I32 = 0
    match get()
    | let r: IT36R => took_arm = 1
    end
    took_arm

class IT36C is IT36T
  new create() => None
  fun get(): (IT36R | None) => None

primitive IT36Run
  fun apply(out: _SyncOut) =>
    out.exit("trait-default-body-match-no-else", IT36C.check())

class val IT37R
  let n: I32
  new val create(n': I32) => n = n'

trait IT37T
  fun get(): (IT37R | None)

  fun check(): I32 =>
    var took_arm: I32 = 0
    match get()
    | let r: IT37R => took_arm = 1
    end
    took_arm

class IT37C is IT37T
  new create() => None
  fun get(): (IT37R | None) => IT37R(1)

primitive IT37Run
  fun apply(out: _SyncOut) =>
    out.exit("trait-default-body-match-no-else-arm-taken", IT37C.check())

class val IT38A
  let n: I32
  new val create(n': I32) => n = n'

class val IT38B
  let n: I32
  new val create(n': I32) => n = n'

trait IT38T
  fun get(): (IT38A | IT38B | None)

  fun check(): I32 =>
    var result: I32 = 0
    match get()
    | let a: IT38A => result = a.n
    | let b: IT38B => result = b.n
    end
    result

class IT38C is IT38T
  new create() => None
  fun get(): (IT38A | IT38B | None) => IT38B(42)

primitive IT38Run
  fun apply(out: _SyncOut) =>
    out.exit("trait-default-body-match-no-else-multi-arm", IT38C.check())

trait IT40T

trait IT40U

interface IT40Src[C: (IT40T #any & Any #share)]
  fun f[A: (IT40U #send & C)](x: Array[A] ref): A ?
  fun name(): String

// With C an IT40T tag, A can only be a tag in f, so an A! is an A.
class IT40K[C: (IT40T #any & Any #share)]
  new create() => None
  fun f[A: (IT40U #send & C)](x: Array[A] ref): A! ? => x(0)?
  fun name(): String => "K"

class IT40L[C: (IT40T #any & Any #share)]
  new create() => None
  fun f[A: (IT40U #send & C)](x: Array[A] ref): A ? => error
  fun name(): String => "L"

primitive IT40Conv
  fun apply[C: (IT40T #any & Any #share)](k: IT40K[C]): IT40Src[C] => k

primitive IT40Run
  fun apply(out: _SyncOut) =>
    let l: IT40Src[IT40T tag] = IT40L[IT40T tag]
    let k = IT40Conv[IT40T tag](IT40K[IT40T tag])
    out.push("method-with-and-constraint-through-interface",
      l.name() + " " + k.name())

class IT41Wrap[X]

interface IT41Steps
  fun one(): IT41Steps
  fun two(): IT41Steps
  fun name(): String

// The types stop growing after some steps, because each step drops E.
class IT41Shift[A, B, C, D, E]
  fun one():
    IT41Shift[U8, IT41Wrap[A], IT41Wrap[B], IT41Wrap[C], IT41Wrap[D]]
  =>
    IT41Shift[U8, IT41Wrap[A], IT41Wrap[B], IT41Wrap[C], IT41Wrap[D]]

  fun two():
    IT41Shift[U8, IT41Wrap[IT41Wrap[A]], IT41Wrap[IT41Wrap[B]],
      IT41Wrap[IT41Wrap[C]], IT41Wrap[IT41Wrap[D]]]
  =>
    IT41Shift[U8, IT41Wrap[IT41Wrap[A]], IT41Wrap[IT41Wrap[B]],
      IT41Wrap[IT41Wrap[C]], IT41Wrap[IT41Wrap[D]]]

  fun name(): String => "shift"

primitive IT41Run
  fun apply(out: _SyncOut) =>
    let x: Any ref = IT41Shift[U8, U8, U8, U8, U8]
    match x
    | let s: IT41Steps =>
      out.push("types-that-grow-often-but-not-forever", s.one().two().name())
    end
