class PL01Disposable
  new create() =>
    None

  fun dispose() =>
    None

  fun value(): I32 =>
    4

class PL01Foo
  let x: I32

  new create() =>
    let body_local = {(): I32 => let x: I32 = 1; x}
    let match_capture = {(y: I32): I32 => match y | let x: I32 => x end}
    let for_name =
      {(): I32 =>
        var total: I32 = 0
        for x in [as I32: 1; 2].values() do total = total + x end
        total
      }
    let with_name = {(): I32 => with x = PL01Disposable do x.value() end}
    let field_init_local =
      {(): I32 =>
        let o = object
          let y: I32 = (let x: I32 = 6; x)
        end
        o.y
      }
    x = body_local() + match_capture(2) + for_name() + with_name() +
      field_init_local()

primitive PL01Run
  fun apply(out: _SyncOut) =>
    out.exit("lambda-local-named-like-unset-field", PL01Foo.x)

interface val PL02Same
  fun apply[A: Any val](a: A): A

interface val PL02Plain
  fun apply(n: I64): I64

interface val PL02Combine[X: Any val]
  fun apply[A: Any val, B: Any val](
    a: Array[(A | None)] val,
    f: {(A): B} val,
    b: B,
    x: X)
    : (B, X)

interface val PL02Pass
  fun apply[A: Any #any](a: A): A^

interface val PL02Size
  fun apply[A: (U8 | U16)](a: A): U32

class PL02Holder[A: Any val]
  let _a: A
  new create(a: A) => _a = a

  fun pair(): {[Z: Any val](Z, A): (Z, A)} val =>
    {[Z: Any val](z, a) => (z, a) }

  fun wider(): {[Z: Any val](Z): Z} val =>
    {[Z: Any #read](z) => z }

  fun constrained(): {[Z: A](Z): (Z | A)} val =>
    {[Z: A](z) => z }

primitive PL02Run
  fun apply(out: _SyncOut) =>
    let same: PL02Same = {[B: Any val](b) => b }
    out.push("lambda-types-from-generic-method", same[String]("same"))
    let result_only: PL02Same = {[B: Any val](b: B) => b }
    out.push("lambda-types-from-generic-method", result_only[String]("result"))
    let parameter_only: PL02Same = {[B: Any val](b): B => b }
    out.push("lambda-types-from-generic-method", parameter_only[String]("parameter"))

    let combine: PL02Combine[U8] = {[P: Any val, Q: Any val](a, f, b, x) =>
      try
        match a(0)?
        | let p: P => (f(p), x)
        else (b, x)
        end
      else (b, x)
      end }
    let text = {(n: I16): String => n.string() }
    let full: Array[(I16 | None)] val = [as (I16 | None): 300]
    let empty: Array[(I16 | None)] val = [as (I16 | None): None]
    (let s, let n) = combine[I16, String](full, text, "none", 1)
    (let s', let n') = combine[I16, String](empty, text, "none", 2)
    out.push("lambda-types-from-generic-method", s + " " + n.string() + " " + s' + " " + n'.string())

    let pass: PL02Pass = {[B: Any #any](b) => consume b }
    out.push("lambda-types-from-generic-method", pass[String iso](recover String.>append("iso") end))

    let size: PL02Size = {[B: (U8 | U16)](b) =>
      iftype B <: U8 then 8 else 16 end }
    out.push("lambda-types-from-generic-method", size[U8](1).string() + " " + size[U16](1).string())

    let either: (PL02Same | PL02Plain) = {(b) => b + 1 }
    match either
    | let p: PL02Plain => out.push("lambda-types-from-generic-method", p(5).string())
    | let g: PL02Same => out.push("lambda-types-from-generic-method", "generic")
    end

    let holder = PL02Holder[U8](3)
    (let z, let a) = holder.pair()[String]("pair", 4)
    out.push("lambda-types-from-generic-method", z + " " + a.string())
    out.push("lambda-types-from-generic-method", holder.wider()[String]("wider"))
    match holder.constrained()[U8](9)
    | let u: U8 => out.push("lambda-types-from-generic-method", u.string())
    end

primitive PL03Run
  fun apply(out: _SyncOut) =>
    let o = object
      fun either[
        A: ({(I32): I32} val | {(I32, I32): I64} val | {(A): I32} val
          | {(A, A): I64} val)](
        a: A)
        : I64
      =>
        match a
        | let f: {(I32): I32} val => f(3).i64()
        | let g: {(I32, I32): I64} val => g(3, 4)
        else
          0
        end
    end

    out.push("lambda-types-in-constraint-of-literal", o.either[{(I32): I32} val]({(x) => x + 1}).string())
    out.push("lambda-types-in-constraint-of-literal",
      o.either[{(I32, I32): I64} val]({(x, y) => (x * y).i64()}).string())

    let l =
      {[A: ({(A): I32} val | {(I32, I32): I64} val | {(A, A): I64} val)](a: A): I64
      =>
        match a
        | let g: {(I32, I32): I64} val => g(5, 6)
        else
          0
        end}

    out.push("lambda-types-in-constraint-of-literal",
      l[{(I32, I32): I64} val]({(x, y) => (x * y).i64()}).string())

primitive PL04P
  fun one(f: {(): U64} val): U64 => f()
  fun two(f: ({(): U64} val | {(U8, U8, U8): U64} val)): U64 =>
    match f
    | let g: {(): U64} val => g()
    else 0
    end
  fun three(f: ({(U8, U64): U64} val | {(U8): U64} val)): U64 =>
    match f
    | let g: {(U8, U64): U64} val => g(1, 1)
    | let g: {(U8): U64} val => g(1)
    end

primitive PL04Run
  fun apply(out: _SyncOut) =>
    out.push("lambda-types-inferred-from-shorter-interface", PL04P.one({(a: U64 = 3): U64 => a }).string())
    out.push("lambda-types-inferred-from-shorter-interface", PL04P.two({(a: U64 = 4) => a }).string())
    out.push("lambda-types-inferred-from-shorter-interface", PL04P.three({(a, b: U64 = 7) => a.u64() + b }).string())

primitive PL05Q
  fun f(x: U32 = 7): U32 => x

primitive PL05G
  fun apply[T: {(): U32} #read](t: T): U32 => t()

primitive PL05Run
  fun apply(out: _SyncOut) =>
    let l = PL05Q~f()
    out.push("lambdas-with-default-arguments-as-shorter-interface", PL05G(l).string())
    let m = {(x: U32 = 8): U32 => x }
    out.push("lambdas-with-default-arguments-as-shorter-interface", PL05G(m).string())

trait PL06NP
  fun get(x: U32): U32

trait PL06P
  fun get(x: U32): U32 ?

class PL06C is (PL06NP & PL06P)
  fun get(x: U32): U32 => x + 7

primitive PL06Run
  fun apply(out: _SyncOut) =>
    let c: PL06C = PL06C
    let np: PL06NP = c
    let p: PL06P = c
    let both: (PL06NP & PL06P) = c

    let a = np.get(1)
    let b = try p.get(2)? else U32(0) end
    let d = both.get(3)

    if (a != 8) or (b != 9) or (d != 10) then
      out.exit("non-partial-concrete-through-partial-and-non-partial-trait", 1); return
    end
    out.push("non-partial-concrete-through-partial-and-non-partial-trait", "ok")

primitive PL07Run
  fun apply(out: _SyncOut) =>
    _call_partial({(s: String val): (String val, String val, String val) ? =>
      if s == "fail" then error end
      (s, s, s)
    })

    let f: {(String val): (String val, String val, String val)} box =
      {(s: String val): (String val, String val, String val) => (s, s, s) }

    (let a, let b, let c) = f("hello")

    if (a != "hello") or (b != "hello") or (c != "hello") then
      out.exit("non-partial-interface-dispatch-segregated-from-partial", 1); return
    end
    out.push("non-partial-interface-dispatch-segregated-from-partial", "ok")

  fun _call_partial(
    p: {(String val): (String val, String val, String val) ?} box)
  =>
    try
      (let x, let y, let z) = p("")?
      if x.size() == 0 then None end
    end

class PL08C
  new create() => None
  fun g(a: U128, b: U128 = 1): U128 => a + b

primitive PL08Run
  fun apply(out: _SyncOut) =>
    let c = PL08C
    let q: {(U128): U128} = c~g()
    out.push("partial-application-as-shorter-interface", q(2).string())

primitive PL09Q
  fun v(fail: Bool): I32 ? => if fail then error end; 7

primitive PL09P
  fun f(
    a: I32 = try PL09Q.v(true)? else -1 end,
    b: I32 = try PL09Q.v(false)? else -1 end)
    : I32
  =>
    a + b

primitive PL09Run
  fun apply(out: _SyncOut) =>
    let g = PL09P~f()
    let h = PL09P~f(1)

    if (g() == 6) and (h() == 8) and (PL09P.f() == 6) then
      out.exit("partial-application-default-argument-handles-error", 1)
    end

class PL10Cell[A: Any #any*]

interface val PL10I
  fun f_pl10(x: U8 = 1): U8

trait val PL10J
  fun f_pl10(x: U8): U8

trait val PL10T[A: Any #any] is PL10J
  fun f_pl10(x: U8): U8 => x
  fun f_pl10(x: U8 = 7): U8 iftype A <: PL10Cell[String iso] ref => x

class val PL10K1 is PL10T[PL10Cell[String iso] ref]
  new val create() => None

class val PL10K2 is PL10T[PL10Cell[String iso^] ref]
  new val create() => None

primitive PL10P
  fun g[X: Any val](x: X): U8 =>
    iftype X <: PL10I val then
      iftype X <: PL10J val then
        (x~f_pl10())()
      else
        0
      end
    else
      0
    end

primitive PL10Run
  fun apply(out: _SyncOut) =>
    let t2: PL10T[PL10Cell[String iso^] ref] = PL10K2
    out.push("partial-application-in-code-of-ephemeral-form", PL10P.g[PL10T[PL10Cell[String iso^] ref] val](t2).string())
    out.push("partial-application-in-code-of-ephemeral-form", PL10P.g[PL10T[PL10Cell[String iso] ref] val](PL10K1).string())

trait val PL11I
  fun f(x: U32 = 1): U32

trait val PL11J
  fun f(x: U32): U32

class val PL11Both is (PL11I & PL11J)
  new val create() => None
  fun f(x: U32 = 4): U32 => x

class val PL11OnlyJ[A: Any #any*] is PL11J
  new val create() => None
  fun f(x: U32): U32 => x

class PL11Cell[A: Any #any*]
  new create() => None
  fun v(): U32 => 0

primitive PL11P
  fun g[X: PL11I val](x: X): U32 =>
    iftype X <: PL11J val then
      (x~f())()
    else
      0
    end

primitive PL11Run
  fun apply(out: _SyncOut) =>
    let j: PL11J = PL11OnlyJ[String iso]
    let k: PL11J = PL11OnlyJ[String iso^]
    out.push("partial-application-in-iftype-beside-ephemeral-forms", PL11P.g[PL11Both](PL11Both).string() + " " + (j.f(2) + k.f(2)).string())
    out.push("partial-application-in-iftype-beside-ephemeral-forms", (PL11Cell[String iso].v() + PL11Cell[String iso^].v()).string())

interface val _PL12Needs
  new val create(x: U32)
  fun f_pl12(x: U32): U32
  fun v_pl12(): U32

interface val _PL12Omits
  new val create(x: (U32 | None) = 1)
  fun f_pl12(x: (U32 | None) = 1): U32
  fun v_pl12(): U32

class val PL12A is _PL12Needs
  let _n: U32
  new val create(x: U32) => _n = x
  fun f_pl12(x: U32): U32 => x
  fun v_pl12(): U32 => _n

class val PL12B is _PL12Omits
  let _n: U32
  new val create(x: (U32 | None) = 4) =>
    _n = match x | let n: U32 => n else 0 end
  fun f_pl12(x: (U32 | None) = 5): U32 => match x | let n: U32 => n else 0 end
  fun v_pl12(): U32 => _n

primitive _PL12Plain[X: _PL12Needs]
  fun apply(x: U32 = 7): X => X(x)

primitive _PL12PlainF
  fun apply(x: U32 = 8): U32 => x

interface val _PL12Needs2
  new val create(x: U32 = 1, y: U32)
  fun v_pl12(): U32

interface val _PL12Omits2
  new val create(x: U32 = 1, y: (U32 | None) = 1)
  fun v_pl12(): U32

class val PL12A2 is _PL12Needs2
  let _n: U32
  new val create(x: U32 = 2, y: U32) => _n = x + y
  fun v_pl12(): U32 => _n

class val PL12B2 is _PL12Omits2
  let _n: U32
  new val create(x: U32 = 3, y: (U32 | None) = 4) =>
    _n = x + match y | let n: U32 => n else 0 end
  fun v_pl12(): U32 => _n

interface _PL12Make[X: _PL12Needs]
  fun box apply(x: U32 = 0): X

primitive PL12P
  fun make[X: _PL12Needs](): U32 =>
    let l = iftype X <: _PL12Omits then X~create() else _PL12Plain[X] end
    l().v_pl12()

  fun make_or_return[X: _PL12Needs](): U32 =>
    let l = iftype X <: _PL12Omits then X~create() else return 9 end
    l().v_pl12()

  fun method[X: _PL12Needs](x: X): U32 =>
    let l = iftype X <: _PL12Omits then x~f_pl12() else _PL12PlainF end
    l()

  fun second[X: _PL12Needs2](): U32 =>
    let l = iftype X <: _PL12Omits2 then X~create() else return 9 end
    l().v_pl12()

  fun through_interface[X: _PL12Needs](): U32 =>
    let l = iftype X <: _PL12Omits then X~create() else return 9 end
    _call[X](l)

  fun _call[X: _PL12Needs](m: _PL12Make[X] box): U32 => m().v_pl12()

  fun nested[X: _PL12Needs](): U32 =>
    let l = iftype X <: _PL12Omits then X~create() else return 9 end
    let n = l~apply()
    n().v_pl12()

primitive PL12Run
  fun apply(out: _SyncOut) =>
    out.push("partial-application-in-iftype-branch-that-does-not-run", PL12P.make[PL12A]().string() + " " + PL12P.make[PL12B]().string())
    out.push("partial-application-in-iftype-branch-that-does-not-run", PL12P.make_or_return[PL12A]().string() + " "
      + PL12P.make_or_return[PL12B]().string())
    out.push("partial-application-in-iftype-branch-that-does-not-run", PL12P.method[PL12A](PL12A(1)).string() + " "
      + PL12P.method[PL12B](PL12B(1)).string())
    out.push("partial-application-in-iftype-branch-that-does-not-run", PL12P.second[PL12A2]().string() + " " + PL12P.second[PL12B2]().string())
    out.push("partial-application-in-iftype-branch-that-does-not-run", PL12P.through_interface[PL12A]().string() + " "
      + PL12P.through_interface[PL12B]().string())
    out.push("partial-application-in-iftype-branch-that-does-not-run", PL12P.nested[PL12A]().string() + " " + PL12P.nested[PL12B]().string())

trait val _PL13I
  fun f(x: U32 = 1): U32

trait val _PL13J
  fun f(x: U32): U32

class val PL13Both is (_PL13I & _PL13J)
  new val create() => None
  fun f(x: U32 = 4): U32 => x

class val PL13OnlyJ is _PL13J
  new val create() => None
  fun f(x: U32): U32 => x

trait val _PL13T
  fun f(x: U32): U32

trait val _PL13Small

class val PL13S is _PL13Small
  new val create() => None

class val PL13Foo[X: _PL13Small val] is _PL13T
  new val create() => None
  fun f(x: U32 = 3): U32 => x

class val PL13Bar is _PL13T
  new val create() => None
  fun f(x: U32): U32 => x

class PL13Cell[A: Any #any*]
  new create() => None
  fun v(): U32 => 0

trait val _PL13GI
  fun f[A: Any val](x: U32 = 1): U32

trait val _PL13GJ
  fun f[A: Any val](x: U32): U32

class val PL13GenericBoth is (_PL13GI & _PL13GJ)
  new val create() => None
  fun f[A: Any val](x: U32 = 5): U32 => x

class val PL13GenericOnlyJ is _PL13GJ
  new val create() => None
  fun f[A: Any val](x: U32): U32 => x

primitive PL13P
  fun generic[X: _PL13GI val](x: X): U32 =>
    iftype X <: _PL13GJ val then (x~f[U8]())() else 0 end

  fun narrowed[X: _PL13I val](x: X): U32 =>
    iftype X <: _PL13J val then (x~f())() else 0 end

  fun provided[X: Any val](): U32 =>
    iftype X <: _PL13Small val then
      let foo = PL13Foo[X]
      (foo~f())()
    else
      0
    end

primitive PL13Run
  fun apply(out: _SyncOut) =>
    let j: _PL13J = PL13OnlyJ
    let t: _PL13T = PL13Bar
    out.push("partial-application-in-iftype-with-wider-receiver-outside", PL13P.narrowed[PL13Both](PL13Both).string() + " " + j.f(2).string())
    out.push("partial-application-in-iftype-with-wider-receiver-outside", PL13P.provided[PL13S]().string() + " " + t.f(1).string())
    let g: _PL13GJ = PL13GenericOnlyJ
    out.push("partial-application-in-iftype-with-wider-receiver-outside", PL13P.generic[PL13GenericBoth](PL13GenericBoth).string() + " "
      + g.f[U8](6).string())
    out.push("partial-application-in-iftype-with-wider-receiver-outside", (PL13Cell[String iso].v() + PL13Cell[String iso^].v()).string())

interface PL14Resize
  fun apply(width: U32, height: U32, depth: U32 = 7): U32

interface PL14Scale
  fun apply(height: U32, width: U32, depth: U32 = 7): U32

class PL14Box
  fun apply(a: U32, b: U32, c: U32 = 7): U32 => (a * 100) + (b * 10) + c

primitive PL14Run
  fun apply(out: _SyncOut) =>
    let x: (PL14Resize & PL14Scale) = PL14Box
    let all = x~apply()
    out.push("partial-application-method-names-differ", all(1, 2).string())
    out.push("partial-application-method-names-differ", all(1, 2 where depth = 3).string())

    let named_bound = x~apply(where depth = 9)
    out.push("partial-application-method-names-differ", named_bound(1, 2).string())

    let first_bound = x~apply(4)
    out.push("partial-application-method-names-differ", first_bound(5).string())

class PL15Cell[A: Any #any*]
class PL15D[A: Any #any]
  let n: U8
  new create(x: U8) => n = x
  new create(x: U8 = 7) iftype A <: PL15Cell[String iso] ref => n = x
primitive PL15Run
  fun apply(out: _SyncOut) =>
    out.push("partial-application-of-constructor-with-ephemeral-form", (PL15D[PL15Cell[String iso] ref]~create())().n.string())
    out.push("partial-application-of-constructor-with-ephemeral-form", PL15D[PL15Cell[String iso^] ref](1).n.string())

class PL16Cell[A: Any #any*]

trait PL16T[A: Any #any]
  fun f(x: U8): U8 => x
  fun f(x: U8 = 7): U8 iftype A <: PL16Cell[String iso] ref => x

class PL16D[A: Any #any] is PL16T[A]
  new create() => None

primitive PL16Run
  fun apply(out: _SyncOut) =>
    out.push("partial-application-of-type-with-ephemeral-form", (PL16D[PL16Cell[String iso] ref]~f())().string())
    out.push("partial-application-of-type-with-ephemeral-form", PL16D[PL16Cell[String iso^] ref].f(1).string())

trait _PL17Named
  fun name_pl17(prefix: String, x: String = "trait"): String

interface _PL17Other
  fun name_pl17(prefix: String, x: String = "interface"): String

class _PL17A is _PL17Named
  new create() => None
  fun name_pl17(prefix: String, x: String = "A"): String => prefix + x

class _PL17B is _PL17Named
  new create() => None
  fun name_pl17(prefix: String, x: String = "B"): String => prefix + x

class _PL17Generic[A: (String | U8)] is _PL17Named
  new create() => None
  fun name_pl17(prefix: String, x: String = iftype A <: U8 then "U8" else "S" end)
    : String => prefix + x

interface _PL17Apply
  fun box apply(prefix: String, x: String = "apply"): String

primitive _PL17Call
  fun of_param[T: _PL17Named #read](x: T): String => (x~name_pl17())("param ")
  fun through(f: _PL17Apply): String => f("through ")

primitive PL17Run
  fun apply(out: _SyncOut) =>
    for t in [as _PL17Named: _PL17A; _PL17B; _PL17Generic[U8]; _PL17Generic[String]].values() do
      let l = t~name_pl17()
      out.push("partial-application-omits-argument", l("direct ") + " " + _PL17Call.through(l) + " "
        + (t~name_pl17("bound "))() + " "
        + (t~name_pl17(where x = "given"))("named ") + " "
        + l("written ", "given"))
    end
    out.push("partial-application-omits-argument", _PL17Call.of_param[_PL17A](_PL17A) + " " + _PL17Call.of_param[_PL17Named](_PL17B)
      + " " + _PL17Call.of_param[_PL17Generic[U8]](_PL17Generic[U8]))
    let ab: (_PL17A | _PL17B) = _PL17B
    let ba: (_PL17B | _PL17A) = _PL17B
    out.push("partial-application-omits-argument", (ab~name_pl17())("union ") + " " + (ba~name_pl17())("union "))
    let isect: (_PL17Named & _PL17Other) = _PL17A
    let isect': (_PL17Other & _PL17Named) = _PL17A
    out.push("partial-application-omits-argument", (isect~name_pl17())("intersection ") + " "
      + (isect'~name_pl17())("intersection "))
    out.push("partial-application-omits-argument", (_PL17A~name_pl17())("known "))

class PL18A
  new create() => None
  fun f_pl18(a: U8): U8 => a

class PL18B
  new create() => None
  fun f_pl18(a: U8, b: U8 = 2): U8 => a + b

interface PL18Short
  fun f_pl18(a: U8): U8

primitive PL18P
  fun pa(u: PL18Short): U8 => let g = u~f_pl18(); g(1)

primitive PL18Run
  fun apply(out: _SyncOut) =>
    out.push("partial-application-on-shorter-interface", PL18P.pa(PL18A).string() + PL18P.pa(PL18B).string())

interface val PL19A
  fun a_pl19()
  fun apply(x: U8 = 1): (String | None)
interface val PL19B
  fun b_pl19()
  fun apply(x: String = "2"): (String | None)
interface val PL19C
  fun c_pl19()
  fun apply(x: (U8 | U16) = U8(3)): (String | None)
interface val PL19D
  fun d_pl19()
  fun apply(x: (U8 | None) = None): (String | Bool)
interface val PL19E
  fun e_pl19()
  fun apply(x: (U8 | U16) = U8(5)): String
interface val PL19F
  fun f_pl19()
  fun ref apply(x: U8 = 6): (String | None)
interface val PL19G
  fun g_pl19()
  fun apply(x: U8 = 7): (String | Bool)

class val PL19All
  fun a_pl19() => None
  fun b_pl19() => None
  fun c_pl19() => None
  fun d_pl19() => None
  fun e_pl19() => None
  fun f_pl19() => None
  fun g_pl19() => None
  fun apply(x: (U8 | U16 | String | None) = "class"): String => x.string()

class PL19Main
  let _out: _SyncOut

  new create(out: _SyncOut) =>
    _out = out
    let all: PL19All = PL19All
    abc(all)
    acb(all)
    cab(all)
    cba(all)
    ac(all)
    ca(all)
    union_first[PL19All](all)
    union_swapped[PL19All](all)
    union_last[PL19All](all)
    not_callable(all)

  fun ref print(x: (String | None | Bool)) =>
    _out.push("partial-application-uses-default-of-class", x.string())

  fun ref abc(x: (PL19A & PL19B & PL19C)) => print(x~apply()())
  fun ref acb(x: (PL19A & PL19C & PL19B)) => print(x~apply()())
  fun ref cab(x: (PL19C & PL19A & PL19B)) => print(x~apply()())
  fun ref cba(x: (PL19C & PL19B & PL19A)) => print(x~apply()())
  fun ref ac(x: (PL19A | PL19C)) => print(x~apply()())
  fun ref ca(x: (PL19C | PL19A)) => print(x~apply()())

  fun ref union_first[X: ((PL19A | PL19D) & PL19E)](x: X) => print(x~apply()())
  fun ref union_swapped[X: ((PL19D | PL19A) & PL19E)](x: X) => print(x~apply()())
  fun ref union_last[X: (PL19E & (PL19D | PL19A))](x: X) => print(x~apply()())

  fun ref not_callable(x: (PL19F & PL19G & PL19A)) => print(x~apply()())

primitive PL19Run
  fun apply(out: _SyncOut) =>
    PL19Main(out)

interface PL20RefMaker
  new ref make_pl20(fail: Bool) ?
  fun can_make_pl20()

interface PL20RefMakerN
  new ref make_pl20(fail: Bool)
  fun never_raises_pl20()

interface PL20TagMaker
  new tag make_pl20(fail: Bool) ?

interface PL20ValMaker
  new val make_pl20(fail: Bool) ?

class PL20CanRaise
  new ref make_pl20(fail: Bool) ? =>
    if fail then error end
  fun can_make_pl20() => None

class PL20NeverRaises
  new ref make_pl20(fail: Bool) => None
  fun can_make_pl20() => None
  fun never_raises_pl20() => None

actor PL20AnActor
  new make_pl20(fail: Bool) => None

primitive PL20APrimitive
  new make_pl20(fail: Bool) ? =>
    if fail then error end

class PL20Guard
  let _disposed: Array[String]

  new create(disposed: Array[String]) =>
    _disposed = disposed

  fun ref dispose() =>
    _disposed.push("disposed")

trait PL20Factory[B: PL20RefMaker ref]
  fun make_pl20(fail: Bool): B ? =>
    B.make_pl20(fail)?

primitive PL20CanRaiseFactory is PL20Factory[PL20CanRaise]
primitive PL20NeverRaisesFactory is PL20Factory[PL20NeverRaises]

primitive PL20Calls
  fun of_ref[B: PL20RefMaker ref](fail: Bool): Bool =>
    try
      B.make_pl20(fail)?
      false
    else
      true
    end

  fun of_tag[B: PL20TagMaker tag](fail: Bool): Bool =>
    try
      B.make_pl20(fail)?
      false
    else
      true
    end

  fun of_val[B: PL20ValMaker val](fail: Bool): Bool =>
    try
      B.make_pl20(fail)?
      false
    else
      true
    end

  fun applied[B: PL20RefMaker ref](fail: Bool): Bool =>
    let make = B~make_pl20()
    try
      make(fail)?
      false
    else
      true
    end

  fun inherited[B: PL20RefMaker ref](factory: PL20Factory[B] val, fail: Bool): Bool =>
    try
      factory.make_pl20(fail)?
      false
    else
      true
    end

  fun narrowed[A: PL20RefMaker ref, B: A](): Bool =>
    iftype A <: PL20RefMakerN ref then
      B.make_pl20(true)
      true
    else
      false
    end

  fun in_else[B: PL20RefMaker ref](log: Array[String]) ? =>
    try
      error
    else
      B.make_pl20(true)?
    then
      log.push("then")
    end

  fun in_with[B: PL20RefMaker ref](log: Array[String]) ? =>
    with guard = PL20Guard(log) do
      B.make_pl20(true)?
    end

class PL20Main
  let _out: _SyncOut
  var _failed: Bool = false

  new create(out: _SyncOut) =>
    _out = out
    check("class", PL20Calls.of_ref[PL20CanRaise](true))
    check("class that succeeds", not PL20Calls.of_ref[PL20CanRaise](false))
    check("class that never raises", not PL20Calls.of_ref[PL20NeverRaises](true))
    check("actor", not PL20Calls.of_tag[PL20AnActor](true))
    check("primitive", PL20Calls.of_val[PL20APrimitive](true))
    check("primitive that succeeds", not PL20Calls.of_val[PL20APrimitive](false))
    check("partial application", PL20Calls.applied[PL20CanRaise](true))
    check("partial application that succeeds",
      not PL20Calls.applied[PL20CanRaise](false))
    check("inherited", PL20Calls.inherited[PL20CanRaise](PL20CanRaiseFactory, true))
    check("inherited that never raises",
      not PL20Calls.inherited[PL20NeverRaises](PL20NeverRaisesFactory, true))

    check("narrowed", PL20Calls.narrowed[PL20NeverRaises, PL20NeverRaises]())
    check("not narrowed", not PL20Calls.narrowed[PL20CanRaise, PL20CanRaise]())

    let log = Array[String]
    let else_raised = try PL20Calls.in_else[PL20CanRaise](log)?; false else true end
    check("else", else_raised)
    let with_raised = try PL20Calls.in_with[PL20CanRaise](log)?; false else true end
    check("with", with_raised)
    check("then and dispose", ",".join(log.values()) == "then,disposed")
    if not _failed then
      _out.push("partial-constructor-through-type-parameter", "ok")
    end

  fun ref check(name: String, passed: Bool) =>
    if not passed then
      _failed = true
      _out.push("partial-constructor-through-type-parameter", "failed: " + name)
    end

primitive PL20Run
  fun apply(out: _SyncOut) =>
    PL20Main(out)

trait PL21G
  fun get(x: U32): U32 ?

class PL21A is PL21G
  fun get(x: U32): U32 => x + 10

class PL21B is PL21G
  fun get(x: U32): U32 ? =>
    if x == 99 then error end
    x + 20

primitive PL21Run
  fun apply(out: _SyncOut) =>
    var total: U32 = 0
    let xs: Array[(PL21A | PL21B)] = [PL21A; PL21B]
    for x in xs.values() do
      total = total + (try x.get(0)? else U32(0) end)
    end

    let b: (PL21A | PL21B) = PL21B
    let caught = try b.get(99)?; false else true end

    if (total != 30) or (not caught) then out.exit("partial-dispatch-through-union-receiver", 1); return end
    out.push("partial-dispatch-through-union-receiver", "ok")

trait PL22P
  fun f(x: U32): (String val, String val, String val) ?

class PL22Big is PL22P
  fun f(x: U32): (String val, String val, String val) => ("a", "b", "c")

class PL22BigP is PL22P
  fun f(x: U32): (String val, String val, String val) ? =>
    if x == 99 then error end
    ("d", "e", "f")

primitive PL22Run
  fun apply(out: _SyncOut) =>
    var ok = true

    let items: Array[PL22P] = [PL22Big; PL22BigP]
    for p in items.values() do
      try
        (let a, let b, let c) = p.f(0)?
        if (a.size() != 1) or (b.size() != 1) or (c.size() != 1) then
          ok = false
        end
      else
        ok = false
      end
    end

    let bp: PL22P = PL22BigP
    let caught =
      try
        bp.f(99)?
        false
      else
        true
      end
    if not caught then ok = false end

    if not ok then out.exit("partial-interface-large-return-and-error-path", 1); return end
    out.push("partial-interface-large-return-and-error-path", "ok")

interface box PL23Doubler
  fun apply_pl23(x: U32): U32 ?

primitive PL23Twice
  fun apply_pl23(x: U32): U32 => x * 2

primitive PL23Run
  fun apply(out: _SyncOut) =>
    let d: PL23Doubler = PL23Twice
    let r = try d.apply_pl23(21)? else U32(0) end
    if r != 42 then out.exit("primitive-non-partial-method-through-partial-interface", 1); return end
    out.push("primitive-non-partial-method-through-partial-interface", "ok")
