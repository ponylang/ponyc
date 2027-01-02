trait IM01T

class IM01C is IM01T
  let n: U8 = 7

  fun box me(): this->IM01C => this

primitive IM01P
  fun branch[A: IM01C trn](a: A): U8 =>
    iftype A! <: (IM01C box & IM01T #read) then
      let b: IM01C box = a.me()
      b.n
    else
      0
    end

  fun guarded[A: IM01C trn, Z: IM01T #read](a: A): U8 => 0
  fun guarded[A: IM01C trn, Z: IM01T #read](a: A): U8 iftype A! <: (IM01C box & Z) =>
    let b: IM01C box = a.me()
    b.n

  fun chained[A: IM01C trn, B: A, Z: IM01T #read](b: B): U8 => 0
  fun chained[A: IM01C trn, B: A, Z: IM01T #read](b: B): U8 iftype A! <: (IM01C box & Z) =>
    let c: IM01C box = b.me()
    c.n

primitive IM01Run
  fun apply(out: _SyncOut) =>
    let ok =
      (IM01P.branch[IM01C trn](recover trn IM01C end) == 7) and
      (IM01P.guarded[IM01C trn, IM01C box](recover trn IM01C end) == 7) and
      (IM01P.guarded[IM01C trn, IM01C val](recover trn IM01C end) == 0) and
      (IM01P.chained[IM01C trn, IM01C trn, IM01C box](recover trn IM01C end) == 7)
    out.exit("iftype-aliased-subject-no-capability-left", if ok then 1 else 0 end)

class IM02T[A: Array[I64] #any]
  var data: A

  new create(data': A) =>
    data = consume data'

  fun box clone_data(): USize =>
    iftype A <: Array[I64] trn then
      data.clone().size()
    elseif A <: Array[I64] val then
      data.clone().size()
    else
      0
    end

primitive IM02Run
  fun apply(out: _SyncOut) =>
    let arr: Array[I64] trn = recover Array[I64] .> push(42) end
    let t = IM02T[Array[I64] trn](consume arr)
    if t.clone_data() == 1 then
      out.exit("iftype-any-narrowed-to-trn-clone", 1)
    end

trait IM03T
  fun operand[A: Any val](a: A): String =>
    let l = {(): String => "x: " + (iftype A <: U8 then "U8" else "other" end)}
    l()

  fun field[A: Any val](a: A, collector: _Collector) =>
    object
      let name: String = iftype A <: U8 then "U8" else "other" end
      be print() => collector.record(0, "iftype-as-operand-in-trait-literal", "field: " + name)
    end.print()

class IM03C is IM03T
  new create() => None

primitive IM03Run
  fun apply(out: _SyncOut, collector: _Collector) =>
    out.push("iftype-as-operand-in-trait-literal", IM03C.operand[U8](1))
    out.push("iftype-as-operand-in-trait-literal", IM03C.operand[String]("s"))
    IM03C.field[U8](1, collector)

interface val IM04Bits
  fun popcount(): U8

interface IM04Show
  fun show_im04(): String

class val IM04Inc[B: IM04Bits] is IM04Show
  let _b: B
  new val create(b: B) => _b = b
  fun show_im04(): String => _b.popcount().string()

primitive IM04P
  fun make[B: Stringable val](b: B): String =>
    iftype B <: U8 then
      let i = IM04Inc[B](b)
      let k1 = {()(i): String => i.show_im04()} val
      let k2 = {()(j = i): String => j.show_im04()} val
      k1() + k2()
    else
      "no"
    end

primitive IM04Run
  fun apply(out: _SyncOut) =>
    out.push("iftype-capture-of-a-value-whose-class-provides-a-type", IM04P.make[U8](31))
    out.push("iftype-capture-of-a-value-whose-class-provides-a-type", IM04P.make[String]("x"))

primitive IM06G
  fun g[A: (U8 | U16)](a: A, b: A): A =>
    let x: A = iftype A <: U8 then return b else b end
    x

  fun h[A: (U8 | U16)](a: A, b: A): A =>
    let x: A = iftype A <: U8 then a else return b end
    x

primitive IM06Run
  fun apply(out: _SyncOut) =>
    out.push("iftype-declared-type-per-branch-with-a-branch-that-returns", IM06G.g[U16](3, 700).string())
    out.push("iftype-declared-type-per-branch-with-a-branch-that-returns", IM06G.g[U8](3, 200).string())
    out.push("iftype-declared-type-per-branch-with-a-branch-that-returns", IM06G.h[U16](3, 700).string())
    out.push("iftype-declared-type-per-branch-with-a-branch-that-returns", IM06G.h[U8](3, 200).string())

interface val IM07HasMax
  new val max_value()

primitive IM07P
  fun f[A: IM07HasMax](a: A,
    s: String = iftype A <: U8 then A.max_value().string() else "no" end): String
  =>
    s

primitive IM07Run
  fun apply(out: _SyncOut) =>
    out.push("iftype-in-a-default-argument", IM07P.f[U8](1))
    out.push("iftype-in-a-default-argument", IM07P.f[U16](1))

trait val IM08Bar

primitive IM08B is IM08Bar

class IM08NeedBar[A: IM08Bar val]
  new create() => None
  fun v(): U8 => 10

trait IM08T
  fun f[X: Any val](x: X,
    y: U8 = iftype X <: IM08Bar then IM08NeedBar[X].v() else 30 end): U8
  =>
    y

interface val IM08HasMax
  new val max_value()

trait IM08Value
  fun f[X: IM08HasMax](x: X,
    y: U64 = iftype X <: U8 then X.max_value().u64() else 7 end): U64
  =>
    y

trait IM08Guarded[A: Any val]
  fun f[X: Any val](x: X, y: U8 = 0): U8 => y
  fun f[X: Any val](x: X,
    y: U8 = iftype X <: IM08Bar then IM08NeedBar[X].v() else 30 end): U8
    iftype A <: U8
  =>
    y

primitive IM08FromT is IM08T
primitive IM08FromValue is IM08Value
primitive IM08FromGuarded is IM08Guarded[U8]
class IM08GenericGuarded[Q: Any val] is IM08Guarded[Q]
  new create() => None

primitive IM08Generic
  fun call[Z: Any val](z: Z): U8 => IM08FromT.f[Z](z)

primitive IM08Run
  fun apply(out: _SyncOut) =>
    out.push("iftype-in-inherited-default-uses-method-type-parameter-narrowing", IM08FromT.f[IM08B](IM08B).string() + " " + IM08FromT.f[U8](7).string())
    out.push("iftype-in-inherited-default-uses-method-type-parameter-narrowing", IM08Generic.call[IM08B](IM08B).string() + " " +
      IM08Generic.call[U8](7).string())
    out.push("iftype-in-inherited-default-uses-method-type-parameter-narrowing", IM08FromGuarded.f[IM08B](IM08B).string() + " " +
      IM08FromGuarded.f[U8](7).string())
    out.push("iftype-in-inherited-default-uses-method-type-parameter-narrowing", IM08GenericGuarded[U8].f[IM08B](IM08B).string() + " " +
      IM08GenericGuarded[U8].f[U8](7).string())
    out.push("iftype-in-inherited-default-uses-method-type-parameter-narrowing", IM08FromValue.f[U8](1).string() + " " +
      IM08FromValue.f[U16](1).string())

interface val IM09Scored
  fun score_im09(): I32

interface val IM09Ranked
  fun rank_im09(): I32

primitive IM09Both is (IM09Scored & IM09Ranked)
  fun score_im09(): I32 => 30
  fun rank_im09(): I32 => 20

primitive IM09ScoredOnly is IM09Scored
  fun score_im09(): I32 => 30

primitive IM09RankedOnly is IM09Ranked
  fun rank_im09(): I32 => 20

trait IM09Group[A: Any val, C: Any val]
  fun expression(a: A, c: C): I32 =>
    iftype (A, C) <: (IM09Scored, IM09Ranked) then
      a.score_im09() + c.rank_im09()
    else
      10
    end

  fun specialization(a: A, c: C): I32 => 10

  fun specialization(a: A, c: C): I32 iftype A <: IM09Scored and C <: IM09Ranked =>
    a.score_im09() + c.rank_im09()

primitive IM09Combined[B: Any val] is IM09Group[B, B]

primitive IM09Run
  fun apply(out: _SyncOut) =>
    if IM09Combined[IM09Both].expression(IM09Both, IM09Both) != 50 then
      out.exit("iftype-inherited-shared-parameter", 1)
    elseif IM09Combined[IM09ScoredOnly].expression(IM09ScoredOnly, IM09ScoredOnly) != 10 then
      out.exit("iftype-inherited-shared-parameter", 2)
    elseif IM09Combined[IM09RankedOnly].expression(IM09RankedOnly, IM09RankedOnly) != 10 then
      out.exit("iftype-inherited-shared-parameter", 3)
    elseif IM09Combined[IM09Both].specialization(IM09Both, IM09Both) != 50 then
      out.exit("iftype-inherited-shared-parameter", 4)
    elseif IM09Combined[IM09ScoredOnly].specialization(IM09ScoredOnly, IM09ScoredOnly) != 10 then
      out.exit("iftype-inherited-shared-parameter", 5)
    elseif IM09Combined[IM09RankedOnly].specialization(IM09RankedOnly, IM09RankedOnly) != 10 then
      out.exit("iftype-inherited-shared-parameter", 6)
    else
      out.exit("iftype-inherited-shared-parameter", 0)
    end

class IM10Wrapper[A: Any val]
  let _value: A
  new create(value: A) => _value = value

  fun test(): USize =>
    var count: USize = 0

    iftype A <: Stringable val then
      let f1 = {()(_value): String => _value.string() }
      count = count + 1

      let v = _value
      let f2 = {()(v): String => v.string() }
      count = count + 1

      let f3 = {()(w = _value): String => w.string() }
      count = count + 1

      let obj = object
        let v: Stringable = _value
        fun apply(): String => v.string()
      end
      count = count + 1

      let t: (A, A) = (_value, _value)
      let f4 = {()(t): String => t._1.string() }
      count = count + 1
    end

    count

class IM10Pair[A: Any val, B: Any val]
  let _a: A
  let _b: B
  new create(a: A, b: B) => _a = a; _b = b

  fun test(): USize =>
    var count: USize = 0

    iftype A <: Stringable val then
      iftype B <: Stringable val then
        let f = {()(_a, _b): String => _a.string() + _b.string() }
        count = count + 1
      end
    end

    count

primitive IM10Run
  fun apply(out: _SyncOut) =>
    let w = IM10Wrapper[U32](42)
    let p = IM10Pair[U32, String](1, "hi")
    if (w.test() == 5) and (p.test() == 1) then
      out.exit("iftype-lambda-capture-narrowing", 1)
    end

interface IM11Named
  fun name_im11(): String

class IM11N is IM11Named
  let _n: String
  new val create(n: String) => _n = n
  fun name_im11(): String => _n

primitive IM11Narrow
  fun apply[A: Any #read, B: IM11N #read](a: A, b: B): String =>
    iftype A <: IM11N val then
      let f = {(x: B->(A | None)): (B->A | None) => x}
      name_im11(f(a)) + " " + name_im11(f(None))
    else
      "not narrowed"
    end

  fun name_im11(x: (IM11N box | None)): String =>
    match x
    | let n: IM11N box => n.name_im11()
    else
      "none"
    end

primitive IM11Run
  fun apply(out: _SyncOut) =>
    out.push("iftype-lambda-viewpoint-over-union", IM11Narrow[IM11N val, IM11N val](IM11N("lambda"), IM11N("b")))
    out.push("iftype-lambda-viewpoint-over-union", IM11Narrow[U8, IM11N val](0, IM11N("b")))

trait IM12T[A, B: Any iso]
  fun go(a: A, b: B): B^ =>
    iftype A <: Stringable then
      let o = object
        fun take(x: B): B^ => consume x
      end
      let r: B = o.take(consume b)
      consume r
    else
      consume b
    end

class IM12C is IM12T[U8, String iso]

trait IM12Tr[X: IM12Tr[X] iso]
  fun ref tick() => None

class IM12Item is IM12Tr[IM12Item iso]

class IM12K[A: Any iso]
  fun go(a: A): A^ =>
    iftype A <: IM12Tr[A] iso then
      let o = object
        fun take(x: A): A^ => consume x
      end
      let r: A = o.take(consume a)
      consume r
    else
      consume a
    end

primitive IM12Run
  fun apply(out: _SyncOut) =>
    let s: String iso = IM12C.go(3, recover String end)
    out.push("iftype-literal-text-keeps-ephemeral-type-parameters", "ok")
    let i: IM12Item iso = IM12K[IM12Item iso].go(recover IM12Item end)
    out.push("iftype-literal-text-keeps-ephemeral-type-parameters", "ok")

trait IM13T

class IM13C is IM13T
  new trn create() => None
  fun box name(): String => "c"

class IM13H[X: Any #any]
  let x: X
  new create(x': X) => x = consume x'

class IM13HA[X: IM13C #any]
  fun tag name(): String => "ha"

trait IM13InTrait[A: IM13C #any, B: IM13HA[A] ref]
  fun literals(b: B, out: _SyncOut) =>
    iftype A <: IM13C box then
      let returns_b = {(x: B): B => x}
      out.push("iftype-literal-with-constraint-that-names-a-narrowing", returns_b(b).name())
      let bare = @{(x: B): B => x}
      out.push("iftype-literal-with-constraint-that-names-a-narrowing", "bare " + bare(b).name())
      let object_literal = object fun name(x: B): String => x.name() end
      out.push("iftype-literal-with-constraint-that-names-a-narrowing", {ref()(object_literal, b): String => object_literal.name(b)}())
    else
      out.push("iftype-literal-with-constraint-that-names-a-narrowing", "else")
    end

class IM13K[X: IM13C #any, Y: IM13HA[X] ref] is IM13InTrait[X, Y]

class IM13InClass[A: IM13C trn]
  let _x: A
  new create(x: A) => _x = consume x
  fun field(out: _SyncOut) =>
    iftype A! <: (IM13C box & IM13T #read) then
      out.push("iftype-literal-with-constraint-that-names-a-narrowing", "field " + _x.name())
      out.push("iftype-literal-with-constraint-that-names-a-narrowing", "created " + A.create().name())
    else
      out.push("iftype-literal-with-constraint-that-names-a-narrowing", "else")
    end

primitive IM13P
  fun specialization[A: IM13C #any, B: IM13HA[A] ref, D: Any val](out: _SyncOut) =>
    iftype A <: IM13C box then
      let l = object
        fun which(): String iftype D <: U8 => "U8"
        fun which(): String => "not U8"
        fun which_b(): String iftype B <: IM13HA[IM13C box] ref => "C box"
        fun which_b(): String => "not C box"
      end
      out.push("iftype-literal-with-constraint-that-names-a-narrowing", l.which() + ", " + l.which_b())
    else
      out.push("iftype-literal-with-constraint-that-names-a-narrowing", "else")
    end

  fun specialization_on_a[A: IM13C #any, B: IM13HA[A] ref](out: _SyncOut) =>
    iftype A! <: IM13C box then
      let l = object
        fun which_a(): String iftype A <: IM13C trn => "C trn"
        fun which_a(): String => "not C trn"
        fun which_b(): String iftype B <: IM13HA[IM13C trn] ref => "C trn"
        fun which_b(): String => "not C trn"
        fun uses(x: IM13H[A], y: B) => None
      end
      out.push("iftype-literal-with-constraint-that-names-a-narrowing", l.which_a() + ", " + l.which_b())
    else
      out.push("iftype-literal-with-constraint-that-names-a-narrowing", "else")
    end

  fun no_capability[A: IM13C trn](a: A, b: IM13H[A], out: _SyncOut) =>
    iftype A! <: (IM13C box & IM13T #read) then
      let f = {(x: A!): A! => x}
      out.push("iftype-literal-with-constraint-that-names-a-narrowing", "trn " + f(a).name())
      let g = {(x: IM13H[A]): IM13H[A] => x}
      out.push("iftype-literal-with-constraint-that-names-a-narrowing", "trn in a class " + g(b).x.name())
      let l = object
        fun which_a(): String iftype A <: IM13C trn => "C trn"
        fun which_a(): String => "not C trn"
        fun uses(x: IM13H[A]) => None
      end
      out.push("iftype-literal-with-constraint-that-names-a-narrowing", l.which_a())
    else
      out.push("iftype-literal-with-constraint-that-names-a-narrowing", "else")
    end

  fun guarded[A: IM13C trn, Z: IM13T #read](a: A, out: _SyncOut) =>
    out.push("iftype-literal-with-constraint-that-names-a-narrowing", "default")
  fun guarded[A: IM13C trn, Z: IM13T #read](a: A, out: _SyncOut)
    iftype A! <: (IM13C box & Z)
  =>
    let f = {(x: A!): A! => x}
    out.push("iftype-literal-with-constraint-that-names-a-narrowing", "guarded " + f(a).name())
    let l = object
      fun which_a(): String iftype A <: IM13C trn => "C trn"
      fun which_a(): String => "not C trn"
      fun uses(x: IM13H[A]) => None
    end
    out.push("iftype-literal-with-constraint-that-names-a-narrowing", l.which_a())
    out.push("iftype-literal-with-constraint-that-names-a-narrowing", "partial application " + a~name()())
    let y: A = consume a
    out.push("iftype-literal-with-constraint-that-names-a-narrowing", "moved " + y.name())

primitive IM13Run
  fun apply(out: _SyncOut) =>
    IM13K[IM13C box, IM13HA[IM13C box] ref].literals(IM13HA[IM13C box], out)
    IM13K[IM13C val, IM13HA[IM13C val] ref].literals(IM13HA[IM13C val], out)
    IM13P.specialization[IM13C box, IM13HA[IM13C box] ref, U8](out)
    IM13P.specialization[IM13C box, IM13HA[IM13C box] ref, String](out)
    IM13P.specialization_on_a[IM13C trn, IM13HA[IM13C trn] ref](out)
    IM13P.specialization_on_a[IM13C box, IM13HA[IM13C box] ref](out)
    IM13P.specialization_on_a[IM13C ref, IM13HA[IM13C ref] ref](out)
    IM13P.no_capability[IM13C trn](
      recover trn IM13C end, IM13H[IM13C trn](recover trn IM13C end), out)
    IM13P.guarded[IM13C trn, IM13T box](recover trn IM13C end, out)
    IM13InClass[IM13C trn](recover trn IM13C end).field(out)

trait val IM14Bar
  fun bar(): String

trait val IM14Qux

class val IM14Baz is (IM14Bar & IM14Qux)
  new val create() => None
  fun bar(): String => "baz"

class val IM14C2 is IM14Bar
  new val create() => None
  fun bar(): String => "c2"

primitive IM14P
  fun f[A: Any val](a: A): String =>
    iftype A <: IM14Bar then
      let arr =
        iftype A <: IM14Qux then
          recover val [a] end
        else
          recover val [a; a] end
        end
      var s = ""
      for x in arr.values() do s = s + x.bar() end
      s
    else
      "no"
    end

primitive IM14Run
  fun apply(out: _SyncOut) =>
    out.push("iftype-nested-result-keeps-outer-narrowing", IM14P.f[IM14Baz](IM14Baz))
    out.push("iftype-nested-result-keeps-outer-narrowing", IM14P.f[IM14C2](IM14C2))
    out.push("iftype-nested-result-keeps-outer-narrowing", IM14P.f[String]("s"))

interface IM15Named
  fun name_im15(): String

class IM15D is IM15Named
  new create() => None
  fun name_im15(): String => "D"

primitive IM15P
  fun f[A: Any #read](a: A): String =>
    iftype A <: IM15Named #read then
      let s: Stringable box = object is Stringable
        fun string(): String iso^ => a.name_im15().clone()
      end
      s.string()
    else
      "else"
    end

primitive IM15Run
  fun apply(out: _SyncOut) =>
    out.push("iftype-object-literal-field-under-capability-set", IM15P.f[IM15D ref](IM15D))
    out.push("iftype-object-literal-field-under-capability-set", IM15P.f[String val]("s"))

interface IM16Named
  fun name_im16(): String

trait IM16Foo[A: Any #read]
  fun f(a: A): String =>
    iftype A <: IM16Named #read then
      let s: Stringable box = object is Stringable
        fun string(): String iso^ => a.name_im16().clone()
      end
      s.string()
    else
      "else"
    end

class IM16D is IM16Named
  new create() => None
  fun name_im16(): String => "D"

class IM16C is IM16Foo[IM16D ref]
  new create() => None

class IM16E is IM16Foo[String val]
  new create() => None

primitive IM16Run
  fun apply(out: _SyncOut) =>
    out.push("iftype-object-literal-field-under-capability-set-in-trait", IM16C.f(IM16D))
    out.push("iftype-object-literal-field-under-capability-set-in-trait", IM16E.f("s"))

class IM17G[A: Any val]
  fun f(a: A): USize =>
    let xs =
      [ iftype A <: String val then
          object let s: String = a fun apply(): USize => s.size() end
        else
          object fun apply(): USize => 0 end
        end ]
    try xs(0)?.apply() else 99 end

primitive IM17Run
  fun apply(out: _SyncOut) =>
    out.push("iftype-object-literal-result-used-outside-the-branch", IM17G[String].f("abc").string() + " " + IM17G[U8].f(1).string())

trait val IM18Bar
  fun bar(): String

class val IM18Baz is IM18Bar
  new val create() => None
  fun bar(): String => "baz"

primitive IM18Helper
  fun take[T: Any val](t: T): String => "took"

primitive IM18P
  fun f[A: Any val](a: A): String =>
    iftype A <: IM18Bar val then
      let p = IM18Helper~take(a)
      p()
    else
      "no"
    end

  fun g[A: Any val](a: A, arr: Array[A] ref): String =>
    iftype A <: IM18Bar val then
      let p = arr~push(a)
      p()
      arr.size().string()
    else
      "no"
    end

  fun h[A: Any val](a: A, arr: Array[A] ref): String =>
    iftype A <: IM18Bar val then
      let p = arr~push()
      p(a)
      arr.size().string()
    else
      "no"
    end

primitive IM18Run
  fun apply(out: _SyncOut) =>
    out.push("iftype-partial-application-in-a-branch", IM18P.f[IM18Baz](IM18Baz))
    out.push("iftype-partial-application-in-a-branch", IM18P.g[IM18Baz](IM18Baz, Array[IM18Baz]))
    out.push("iftype-partial-application-in-a-branch", IM18P.h[IM18Baz](IM18Baz, Array[IM18Baz]))
    out.push("iftype-partial-application-in-a-branch", IM18P.f[U8](1))
    out.push("iftype-partial-application-in-a-branch", IM18P.g[U8](1, Array[U8]))
    out.push("iftype-partial-application-in-a-branch", IM18P.h[U8](1, Array[U8]))

class val IM19Q
  new val create() => None

primitive IM19Id
  fun id[T: Any val](t: T): T => t

primitive IM19P
  fun f[A: Any val](a: A): String =>
    iftype A <: Stringable val then
      let p = IM19Id~id[A](a)
      let r: A = p()
      r.string()
    else
      "no"
    end

primitive IM19Run
  fun apply(out: _SyncOut) =>
    out.push("iftype-partial-application-result-in-a-branch", IM19P.f[String]("x"))
    out.push("iftype-partial-application-result-in-a-branch", IM19P.f[IM19Q](IM19Q))

class iso IM20T[A: Array[I64] #send]
  var data: A

  new iso create() =>
    data = recover Array[I64] end

  fun ref push(v: I64) =>
    iftype A <: Array[I64] iso then
      data.push(v)
    elseif A <: Array[I64] val then
      data = recover data.clone() .> push(v) end
    end

  fun box size(): USize =>
    iftype A <: Array[I64] val then
      data.size()
    else
      0
    end

primitive IM20Run
  fun apply(out: _SyncOut) =>
    let t = IM20T[Array[I64] val].create()
    t.push(42)
    if t.size() == 1 then
      out.exit("iftype-send-narrowed-to-val", 1)
    end

trait val IM21TT[Y: IM21TT[Y] val]
  fun val name(): String

class val IM21W is IM21TT[IM21W]
  new val create() => None
  fun val name(): String => "w"

trait IM21T[A: Any val]
  fun f(a: A): String =>
    let o = object
      fun k[X: Any val](x: X): String =>
        iftype (A, X) <: (IM21TT[A] val, Stringable val) then
          let y: A = a
          y.name() + " " + x.string()
        else
          "no"
        end
    end
    o.k[U8](1)

class IM21C is IM21T[IM21W]
  new create() => None

class val IM21Q
  new val create() => None

class IM21D is IM21T[IM21Q]
  new create() => None

primitive IM21Run
  fun apply(out: _SyncOut) =>
    out.push("iftype-supertype-names-narrowed-parameter-in-trait-literal", IM21C.f(IM21W))
    out.push("iftype-supertype-names-narrowed-parameter-in-trait-literal", IM21D.f(IM21Q))

trait IM22T[A: Any val]
  fun f(a: A): String =>
    let o = object
      fun k[X: Any val](x: X): String =>
        iftype (A, X) <: (Stringable val, Stringable val) then
          "both " + a.string() + " " + x.string()
        else
          "no"
        end
    end
    o.k[U8](1)

  fun h(a: A): String =>
    let l =
      {[X: Any val](x: X): String =>
        iftype (A, X) <: (Stringable val, Stringable val) then
          "lboth " + a.string() + " " + x.string()
        else
          "lno"
        end
      } val
    l[U8](1)

class IM22C is IM22T[U8]
  new create() => None

class val IM22Q
  new val create() => None

class IM22D is IM22T[IM22Q]
  new create() => None

primitive IM22Run
  fun apply(out: _SyncOut) =>
    out.push("iftype-tuple-subject-in-trait-literal", IM22C.f(2))
    out.push("iftype-tuple-subject-in-trait-literal", IM22C.h(2))
    out.push("iftype-tuple-subject-in-trait-literal", IM22D.f(IM22Q))
    out.push("iftype-tuple-subject-in-trait-literal", IM22D.h(IM22Q))

class \nosupertype\ IM23N

primitive IM23Check[A]
  fun apply(): String =>
    iftype A <: Any #any then "subtype of Any" else "not a subtype of Any" end

primitive IM23Run
  fun apply(out: _SyncOut) =>
    out.push("iftype-tuple-with-nosupertype-element", "(N, N): " + IM23Check[(IM23N, IM23N)]())
    out.push("iftype-tuple-with-nosupertype-element", "(U32, U32): " + IM23Check[(U32, U32)]())

class IM24G[A]
  fun lambda(a: A): Bool =>
    let l = {(y: A): Bool =>
      iftype A <: Stringable #read then y.string() == "1" else false end }
    l(consume a)

  fun literal(a: A): Bool =>
    let o = object
      fun apply(y: A): Bool =>
        iftype A <: Stringable #read then y.string() == "1" else false end
    end
    o(consume a)

primitive IM24P
  fun method[A](a: A): Bool =>
    let o = object
      fun apply(y: A): Bool =>
        iftype A <: Stringable #read then y.string() == "1" else false end
    end
    o(consume a)

trait IM24T[A]
  fun default(a: A): Bool =>
    let o = object
      fun apply(y: A): Bool =>
        iftype A <: Stringable #read then y.string() == "1" else false end
    end
    o(consume a)

class IM24Concrete is IM24T[U8]
class IM24ConcreteNot is IM24T[Env]
class IM24Renamed[B] is IM24T[B]
class IM24Same[A] is IM24T[A]

class IM24Pair[A, B]
  fun tuple(a: A, b: B): Bool =>
    let l = {(x: A, y: B): Bool =>
      iftype (A, B) <: (Stringable #read, Stringable #read) then
        (x.string() + y.string()) == "12"
      else
        false
      end }
    l(consume a, consume b)

trait IM24S
  fun f[X: Any val](x: X): U8 => 0
  fun f[X: Any val](x: X): U8 iftype X <: U32 val => 1

class IM24Guarded[R]
  fun make(): IM24S =>
    object ref is IM24S
      fun f[X: Any val](x: X): U8 iftype R <: U32 val => 9
    end

class IM24GuardedPair[R, Q]
  fun make(): IM24S =>
    object ref is IM24S
      fun f[X: Any val](x: X): U8 iftype (R, Q) <: (U32 val, U32 val) => 9
    end

class IM24GuardedEither[R]
  fun make(): IM24S =>
    object ref is IM24S
      fun f[X: Any val](x: X): U8 iftype R <: U32 val or R <: U16 val => 9
    end

primitive IM24Run
  fun apply(env: Env, out: _SyncOut) =>
    var code: I32 = 1
    if (not IM24G[U8].lambda(1)) or IM24G[Env].lambda(env) then code = code or 2 end
    if (not IM24G[U8].literal(1)) or IM24G[Env].literal(env) then code = code or 4 end
    if (not IM24P.method[U8](1)) or IM24P.method[Env](env) then code = code or 8 end
    if (not IM24Concrete.default(1)) or IM24ConcreteNot.default(env)
      or (not IM24Renamed[U8].default(1)) or IM24Renamed[Env].default(env)
      or (not IM24Same[U8].default(1)) or IM24Same[Env].default(env)
    then
      code = code or 16
    end
    if (not IM24Pair[U8, U8].tuple(1, 2)) or IM24Pair[U8, Env].tuple(1, env) then
      code = code or 32
    end
    if (IM24Guarded[String].make().f[U32](1) != 1)
      or (IM24Guarded[U32].make().f[String]("a") != 9)
    then
      code = code or 64
    end
    if (IM24GuardedPair[U32, String].make().f[U32](1) != 1)
      or (IM24GuardedPair[U32, U32].make().f[String]("a") != 9)
      or (IM24GuardedEither[String].make().f[U32](1) != 1)
      or (IM24GuardedEither[U16].make().f[String]("a") != 9)
    then
      code = code or 128
    end
    out.exit("iftype-unconstrained-type-parameter-in-literal", code)

class IM25C

primitive IM25Condition[A: Any #read]
  fun apply(): String =>
    iftype A <: (IM25C ref | IM25C box) then "yes" else "no" end

primitive IM25Guard[A: Any #read]
  fun apply(): String => "no"
  fun apply(): String iftype A <: (IM25C ref | IM25C box) => "yes"

primitive IM25Pair[A: Any #read, B: Any #read]
  fun apply(): String =>
    iftype (A, B) <: ((IM25C ref | IM25C box), IM25C val) then "yes" else "no" end

trait val IM25Inherited[A: Any #read]
  fun choose_im25(): String => "no"
  fun choose_im25(): String iftype A <: (IM25C ref | IM25C box) => "yes"

primitive IM25Inherits[A: Any #read] is IM25Inherited[A]

primitive IM25Argument[A: Any #read = (IM25C val | IM25C box)]
  fun apply(): String =>
    iftype A <: IM25C box then "box" else "other" end

primitive IM25Infer
  fun apply[A: (IM25C ref | IM25C box)](x: A): String =>
    iftype A <: IM25C ref then "ref" else "box" end

primitive IM25Branches[A: Any #read]
  fun apply(): String =>
    iftype A <: (IM25C ref | IM25C box) then "first" elseif A <: IM25C ref then "second"
    else "none" end

primitive IM25Constraint[A: (IM25C ref | IM25C box)]
  fun apply(): String => "ok"

interface val IM25Choose[A: Any #read]
  fun choose_im25(): (U8 | String) iftype A <: (Any val | Any box)
  fun choose_im25(): (U8 | String)

primitive IM25Chooser[A: Any #read]
  fun choose_im25(): (U8 | String) iftype A <: (Any val | Any box) => "special"
  fun choose_im25(): (U8 | String) => 0

primitive IM25Run
  fun apply(out: _SyncOut) =>
    out.push("iftype-union-of-capabilities", "ref " + IM25Condition[IM25C ref]() + " " + IM25Guard[IM25C ref]() + " " +
      IM25Pair[IM25C ref, IM25C val]() + " " + IM25Inherits[IM25C ref].choose_im25())
    out.push("iftype-union-of-capabilities", "box " + IM25Condition[IM25C box]() + " " + IM25Guard[IM25C box]() + " " +
      IM25Pair[IM25C box, IM25C val]() + " " + IM25Inherits[IM25C box].choose_im25())
    out.push("iftype-union-of-capabilities", "val " + IM25Condition[IM25C val]() + " " + IM25Guard[IM25C val]() + " " +
      IM25Pair[IM25C val, IM25C val]() + " " + IM25Inherits[IM25C val].choose_im25())
    out.push("iftype-union-of-capabilities", IM25Constraint[IM25C ref]() + " " + IM25Constraint[IM25C box]())

    out.push("iftype-union-of-capabilities", IM25Argument[(IM25C val | IM25C box)]() + " " + IM25Argument())

    let mutable_c: IM25C ref = IM25C
    let boxed_c: IM25C box = mutable_c
    out.push("iftype-union-of-capabilities", IM25Infer(mutable_c) + " " + IM25Infer(boxed_c))

    let boxed: IM25Choose[IM25C box] = IM25Chooser[IM25C box]
    let value: IM25Choose[IM25C val] = IM25Chooser[IM25C val]
    let mutable: IM25Choose[IM25C ref] = IM25Chooser[IM25C ref]
    out.push("iftype-union-of-capabilities", boxed.choose_im25().string() + " " + value.choose_im25().string() +
      " " + mutable.choose_im25().string())

    out.push("iftype-union-of-capabilities", IM25Branches[IM25C ref]() + " " + IM25Branches[IM25C box]() + " " +
      IM25Branches[IM25C val]())

trait val IM26Bar
  fun bar(): String

class val IM26Baz is IM26Bar
  new val create() => None
  fun bar(): String => "baz"

primitive IM26P
  fun f[A: Any val](a: A): String =>
    iftype A <: IM26Bar then
      let w = while true do break a else a end
      let z: A = w
      z.bar()
    else
      "no"
    end

  fun g[A: Any val](a: A, c: Bool): String =>
    iftype A <: IM26Bar then
      let w = if c then (a, 7) else (a, U8(1)) end
      let z: (A, U8) = w
      let v = while true do break (a, 7) else (a, U8(2)) end
      let y: (A, U8) = v
      z._1.bar() + z._2.string() + y._2.string()
    else
      "no"
    end

primitive IM26Run
  fun apply(out: _SyncOut) =>
    out.push("iftype-value-that-stays-inside-the-branch", IM26P.f[IM26Baz](IM26Baz))
    out.push("iftype-value-that-stays-inside-the-branch", IM26P.g[IM26Baz](IM26Baz, true))

interface val IM27Small
  fun small(): String

class val IM27Only[T: IM27Small]
  let _t: T
  new val create(t: T) => _t = t
  fun tell(): String => "only " + _t.small()

primitive IM27K is IM27Small
  fun small(): String => "k"

primitive IM27Show
  fun apply[X: Any val = Any val](x: X): String =>
    iftype X <: U8 then
      "X is U8"
    else
      match x
      | let k: IM27Only[IM27K] => k.tell()
      | let u: U8 => "u8 " + u.string()
      | let u: U16 => "u16 " + u.string()
      else
        "other"
      end
    end

  fun two[X: Any val](x: X, y: X): String =>
    apply[X](x) + ", " + apply[X](y)

class IM27Cell[X: Any val]
  let x: X
  new create(y: X, x': X) => x = x'

// Each iftype has no valid type before its call has a type argument for X.
primitive IM27P
  fun f[A: Any val](a: A, v: Any val): String =>
    let bound =
      IM27Show~apply(iftype A <: IM27Small then IM27Only[A](a) else U8(3) end)
    "; ".join(
      [ IM27Show(iftype A <: IM27Small then IM27Only[A](a) else U8(1) end)
        IM27Show.two(
          iftype A <: IM27Small then IM27Only[A](a)
          elseif A <: U16 then a
          else U8(2) end, v)
        bound()
        IM27Show(IM27Cell(v,
          iftype A <: IM27Small then IM27Only[A](a) else U8(4) end).x)
      ].values())

primitive IM27Run
  fun apply(out: _SyncOut) =>
    out.push("iftype-argument-without-type-argument",
      IM27P.f[IM27K](IM27K, U8(9)))
    out.push("iftype-argument-without-type-argument",
      IM27P.f[U16](5, U8(9)))
    out.push("iftype-argument-without-type-argument",
      IM27P.f[None](None, U8(9)))

trait IMIsectA
trait IMIsectB
class IMIsectC is (IMIsectA & IMIsectB)

// In a condition, the members of an `&` keep their own capabilities. No type is
// both a `ref` and a `box` there, so the first condition doesn't hold.
primitive IMIsectP
  fun different[A](x: A): String =>
    iftype A <: ((IMIsectA ref & IMIsectB box) | U8) then "yes" else "no" end

  fun same[A](x: A): String =>
    iftype A <: ((IMIsectA ref & IMIsectB ref) | U8) then "yes" else "no" end

primitive IMIsectRun
  fun apply(out: _SyncOut) =>
    out.push("iftype-capabilities-in-a-condition",
      IMIsectP.different[IMIsectC ref](IMIsectC) + ", " +
      IMIsectP.same[IMIsectC ref](IMIsectC) + ", " + IMIsectP.different[U8](1))

class IM28Cell
  var f: String = ""

// The elements that go to a `_` have no type outside of their branch.
primitive IM28P
  fun untyped[A](a: A): String =>
    (let x, _) = iftype A <: (U8, #read) then a else (U8(7), "") end
    x.string()

  fun typed[A](a: A): String =>
    (_, let x: (String | None)) =
      iftype A <: (#read, String) then a else (U8(0), None) end
    match x
    | let s: String => s
    | None => "none"
    end

  fun field[A](a: A): String =>
    let c = IM28Cell
    (c.f, _) = iftype A <: (String, #read) then a else ("else", U8(0)) end
    c.f

  fun nested[A, B](a: A, b: B): String =>
    ((let x, _), let y) =
      iftype A <: ((U8, #read), U16) then
        iftype B <: ((U8, #read), U16) then b else a end
      else
        ((U8(9), ""), U16(10))
      end
    x.string() + " " + y.string()

  fun literal[A](a: A): String =>
    (let x, _) = iftype A <: (U16, #read) then a else (300, "") end
    x.string()

primitive IM28Run
  fun apply(out: _SyncOut) =>
    let u8 = IM28P.untyped[(U8, String)]((1, "s"))
    let tuple = IM28P.untyped[(U8, (U64, None))]((2, (3, None)))
    let other = IM28P.untyped[String]("s")
    out.push("iftype-with-a-discarded-element",
      u8 + ", " + tuple + ", " + other)

    let five = IM28P.typed[(U64, String)]((5, "five"))
    let none = IM28P.typed[String]("s")
    out.push("iftype-with-a-discarded-element", five + ", " + none)

    let written = IM28P.field[(String, Array[U8])](("then", [1]))
    let fallback = IM28P.field[None](None)
    out.push("iftype-with-a-discarded-element", written + ", " + fallback)

    let inner = IM28P.nested[((U8, String), U16), ((U8, U32), U16)](
      ((1, "s"), 2), ((3, 4), 5))
    let outer = IM28P.nested[((U8, String), U16), None](((1, "s"), 2), None)
    let neither = IM28P.nested[None, None](None, None)
    out.push("iftype-with-a-discarded-element",
      inner + ", " + outer + ", " + neither)

    let typed = IM28P.literal[(U16, String)]((1, "s"))
    let literal = IM28P.literal[None](None)
    out.push("iftype-with-a-discarded-element", typed + ", " + literal)
