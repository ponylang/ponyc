type UT01Opt[X] is (X | None)
type UT01Id[X] is X

class UT01D[A]
  fun go(n: USize): USize =>
    if n == 0 then 0 else 1 + UT01D[UT01Opt[A]].go(n - 1) end

class UT01E[A]
  fun go(n: USize): USize =>
    if n == 0 then 0 else 1 + UT01E[UT01Id[A]].go(n - 1) end

primitive UT01Run
  fun apply(out: _SyncOut) =>
    out.push("alias-in-its-own-type-argument-ends", UT01D[U8].go(5).string())
    out.push("alias-in-its-own-type-argument-ends", UT01E[U8].go(6).string())

class UT02C

type UT02Id[X: #any*] is X
type UT02Aliased[X: #any*] is X!

primitive UT02Cap
  fun apply[A: #any*](): String =>
    iftype A <: UT02C iso then
      "iso"
    elseif A <: UT02C iso^ then
      "iso^"
    elseif A <: UT02C tag then
      "tag"
    else
      "other"
    end

  fun of_iso[A: UT02C iso](): String => UT02Cap[A]()

primitive UT02Generic
  fun apply[X: UT02C #any*](): String =>
    ", ".join([
      UT02Cap[X]()
      UT02Cap.of_iso[UT02Id[X] iso]()
      UT02Cap.of_iso[UT02Aliased[X] iso]()
      UT02Cap[UT02Id[X] iso^]()
      UT02Cap[UT02Id[X^] tag]()
    ].values())

primitive UT02Run
  fun apply(out: _SyncOut) =>
    out.push("capability-on-type-alias-replaces-ephemerality", UT02Generic[UT02C iso^]())
    out.push("capability-on-type-alias-replaces-ephemerality", UT02Generic[UT02C iso]())
    out.push("capability-on-type-alias-replaces-ephemerality", UT02Generic[UT02C tag]())
    out.push("capability-on-type-alias-replaces-ephemerality", UT02Cap.of_iso[UT02Id[UT02C iso^] iso]())
    out.push("capability-on-type-alias-replaces-ephemerality", UT02Cap.of_iso[UT02Aliased[UT02C iso] iso]())

type UT03Inner is ((U8, U8) | (U16, U16))
type UT03Mid is (UT03Inner | (I32, I32))

primitive UT03Run
  fun apply(out: _SyncOut) =>
    let x: (UT03Inner | (I32, I32)) = (U16(3), U16(4))
    (let a, let b) = x
    let y: (U32, UT03Mid) = (U32(1), (U8(5), U8(6)))
    (let c, (let d, let e)) = y

    var ok = false
    match (a, b)
    | (let a': U16, let b': U16) => ok = (a' == 3) and (b' == 4)
    end
    match (d, e)
    | (let d': U8, let e': U8) =>
      ok = ok and (c == 1) and (d' == 5) and (e' == 6)
    else
      ok = false
    end
    if ok then out.exit("destructure-union-through-alias", 1) end

class val UT04A
class val UT04Box[T]

type UT04One is (UT04A | UT04Box[UT04One])
type UT04Four is (UT04A | UT04Box[(UT04A | UT04Box[(UT04A | UT04Box[(UT04A | UT04Box[UT04Four])])])])
type UT04Five is (UT04A | UT04Box[(UT04A | UT04Box[(UT04A | UT04Box[(UT04A | UT04Box[(UT04A | UT04Box[UT04Five])])])])])

class UT04S[X]

class UT04C
  fun get_ut04(): (UT04S[UT04Four] | None) => UT04S[UT04Four]

interface UT04I
  fun get_ut04(): (UT04S[UT04One] | None)

interface UT04J
  fun get_ut04(): (UT04S[UT04Five] | None)

primitive UT04Run
  fun apply(out: _SyncOut) =>
    let i: UT04I = UT04C
    let j: UT04J = i
    match j.get_ut04()
    | let s: UT04S[UT04Five] => out.exit("equivalent-recursive-aliases-in-match", 1)
    | None => out.exit("equivalent-recursive-aliases-in-match", 2)
    end

class UT05X
class UT05I[A: #any*]

type UT05Give[A] is (UT05I[A^] | None)
type UT05Hold[A] is (None | UT05I[A])

trait UT05Tr[A]
  fun name(): String

class UT05C[A] is UT05Tr[A]
  fun name(): String => "C"

class UT05D[A] is UT05Tr[A]
  fun name(): String => "D"

class UT05E[A]
  fun name(): String => "E"

class UT05F[A]
  fun name(): String => "F"

primitive UT05P
  fun give(a: (UT05Tr[UT05Give[UT05X iso]] | String)): String =>
    match a
    | let t: UT05Tr[UT05Give[UT05X iso]] => "matched " + t.name()
    | let s: String => "String of size " + s.size().string()
    end

  fun hold(a: (UT05Tr[UT05Hold[UT05X iso]] | String)): String =>
    match a
    | let t: UT05Tr[UT05Hold[UT05X iso]] => "matched " + t.name()
    | let s: String => "String of size " + s.size().string()
    end

  fun union_give(a: (UT05E[UT05Give[UT05X iso]] | UT05F[UT05Give[UT05X iso]])): String => a.name()
  fun union_hold(a: (UT05E[UT05Hold[UT05X iso]] | UT05F[UT05Hold[UT05X iso]])): String => a.name()

class UT05Make[A]
  fun c(): (UT05Tr[A] | String) => UT05C[A]
  fun kind(): String =>
    iftype A <: UT05Give[UT05X iso] then "give" else "hold" end

primitive UT05Run
  fun apply(out: _SyncOut) =>
    out.push("equivalent-types-provide-the-traits-with-ephemeral-type-args", UT05P.give(UT05C[UT05Give[UT05X iso]]))
    out.push("equivalent-types-provide-the-traits-with-ephemeral-type-args", UT05P.hold(UT05C[UT05Hold[UT05X iso]]))
    out.push("equivalent-types-provide-the-traits-with-ephemeral-type-args", UT05P.hold(UT05D[UT05Hold[UT05X iso]]))
    out.push("equivalent-types-provide-the-traits-with-ephemeral-type-args", UT05P.give(UT05D[UT05Give[UT05X iso]]))
    match UT05Make[UT05Give[UT05X iso]].c()
    | let t: UT05Tr[UT05Give[UT05X iso]] => out.push("equivalent-types-provide-the-traits-with-ephemeral-type-args", "made " + t.name())
    | let s: String => out.push("equivalent-types-provide-the-traits-with-ephemeral-type-args", "String of size " + s.size().string())
    end
    match UT05Make[UT05Hold[UT05X iso]].c()
    | let t: UT05Tr[UT05Hold[UT05X iso]] => out.push("equivalent-types-provide-the-traits-with-ephemeral-type-args", "made " + t.name())
    | let s: String => out.push("equivalent-types-provide-the-traits-with-ephemeral-type-args", "String of size " + s.size().string())
    end
    out.push("equivalent-types-provide-the-traits-with-ephemeral-type-args", UT05Make[UT05Give[UT05X iso]].kind())
    out.push("equivalent-types-provide-the-traits-with-ephemeral-type-args", UT05Make[UT05Hold[UT05X iso]].kind())
    out.push("equivalent-types-provide-the-traits-with-ephemeral-type-args", UT05P.union_give(UT05E[UT05Give[UT05X iso]]))
    out.push("equivalent-types-provide-the-traits-with-ephemeral-type-args", UT05P.union_hold(UT05E[UT05Hold[UT05X iso]]))
    out.push("equivalent-types-provide-the-traits-with-ephemeral-type-args", UT05P.union_hold(UT05F[UT05Hold[UT05X iso]]))
    out.push("equivalent-types-provide-the-traits-with-ephemeral-type-args", UT05P.union_give(UT05F[UT05Give[UT05X iso]]))

class UT06Inner
  var w: U64 = 9

class UT06C
  var v: U64 = 3
  var i: UT06Inner = UT06Inner
  fun me(): this->UT06C => this
  fun inner(): this->UT06Inner => i

type UT06Either is (UT06C box | UT06C box)

class UT06Constrained[A: UT06C #read]
  let a: A
  new create(a': A) => a = a'
  fun f(): U64 => a.v
  fun through(): U64 => a.me().v + a.inner().w

class UT06Narrowed[A]
  let a: A
  new create(a': A) => a = consume a'
  fun f(): U64 => iftype A <: UT06C #read then a.me().v else 0 end
  fun chain(): U64 => iftype A <: UT06C #read then a.me().i.w else 0 end
  fun through(): U64 => iftype A <: UT06C #read then a.inner().w else 0 end

primitive UT06P
  fun f[A: UT06C #read](a: A): U64 => a.v

primitive UT06Run
  fun apply(out: _SyncOut) =>
    let c: UT06C ref = UT06C
    out.push("field-of-value-with-redundant-union-type-argument", "constraint " + UT06Constrained[UT06Either](c).f().string())
    out.push("field-of-value-with-redundant-union-type-argument", "viewpoint " + UT06Constrained[UT06Either](c).through().string())
    out.push("field-of-value-with-redundant-union-type-argument", "method " + UT06P.f[UT06Either](c).string())
    let n = UT06Narrowed[(UT06C ref | UT06C box)](c)
    out.push("field-of-value-with-redundant-union-type-argument", "narrowed " + n.f().string())
    out.push("field-of-value-with-redundant-union-type-argument", "chain " + n.chain().string())
    out.push("field-of-value-with-redundant-union-type-argument", "result " + n.through().string())
    let v = UT06Narrowed[(UT06C ref | UT06C val)](c)
    out.push("field-of-value-with-redundant-union-type-argument", "ref or val " + v.f().string())

class UT07C
  fun num(): USize => 7
  fun me(): this->UT07C => this

type UT07Either is (UT07C val | UT07C box)

primitive UT07P
  fun direct[A: UT07Either](a: A): USize => a.num()
  fun through[A: UT07Either, B: A](b: B): USize => b.num()
  fun view[A: UT07Either](a: A): USize => a.me().num()
  fun narrowed[A: Any #any](a: A): USize =>
    iftype A <: UT07Either then a.me().num() else 0 end

primitive UT07Run
  fun apply(out: _SyncOut) =>
    let v: UT07C val = recover UT07C end
    let r: UT07C ref = UT07C
    out.push("member-of-value-with-redundant-union-constraint", "direct " + (UT07P.direct[UT07C val](v) + UT07P.direct[UT07C box](r)).string())
    out.push("member-of-value-with-redundant-union-constraint", "through " + UT07P.through[UT07C val, UT07C val](v).string())
    out.push("member-of-value-with-redundant-union-constraint", "view " + (UT07P.view[UT07C val](v) + UT07P.view[UT07C box](r)).string())
    out.push("member-of-value-with-redundant-union-constraint", "narrowed val " + UT07P.narrowed[UT07C val](v).string())
    out.push("member-of-value-with-redundant-union-constraint", "narrowed box " + UT07P.narrowed[UT07C box](r).string())
    out.push("member-of-value-with-redundant-union-constraint", "narrowed ref " + UT07P.narrowed[UT07C ref](r).string())

class val UT08W[E]

interface val UT08L[A: Any val, B: Any val, C: Any val]
  fun push_ut08[Y: Any val](): (UT08T[Y, A, B] | UT08L[Y, A, B])
  fun name_ut08(): String

class val UT08G0[A: Any val, B: Any val, C: Any val]
  new val create() => None
  fun push_ut08[Y: Any val](): UT08G1[Y, A, B] => UT08G1[Y, A, B]
  fun name_ut08(): String => "G0"

class val UT08G1[A: Any val, B: Any val, C: Any val]
  new val create() => None
  fun push_ut08[Y: Any val](): UT08G2[Y, A, B] => UT08G2[Y, A, B]
  fun name_ut08(): String => "G1"

class val UT08G2[A: Any val, B: Any val, C: Any val]
  new val create() => None
  fun push_ut08[Y: Any val](): UT08G3[Y, A, B] => UT08G3[Y, A, B]
  fun name_ut08(): String => "G2"

interface val UT08T[A: Any val, B: Any val, C: Any val]
  fun m0_ut08(): UT08T[B, C, A]
  fun m1_ut08(): UT08T[B, A, C]
  fun m2_ut08(): UT08T[A, A, C]
  fun name_ut08(): String

class val UT08G3[A: Any val, B: Any val, C: Any val]
  new val create() => None
  fun m0_ut08(): UT08G3[B, C, A] => UT08G3[B, C, A]
  fun m1_ut08(): UT08G3[B, A, C] => UT08G3[B, A, C]
  fun m2_ut08(): UT08G3[A, A, C] => UT08G3[A, A, C]
  fun name_ut08(): String => "G3"

primitive UT08Run
  fun apply(out: _SyncOut) =>
    let t0: UT08L[None, None, None] = UT08G0[None, None, None]
    match t0.push_ut08[UT08W[U8]]()
    | let t1: UT08L[UT08W[U8], None, None] =>
      match t1.push_ut08[UT08W[UT08W[UT08W[U8]]]]()
      | let t2: UT08L[UT08W[UT08W[UT08W[U8]]], UT08W[U8], None] =>
        let u = t2.push_ut08[UT08W[UT08W[UT08W[UT08W[UT08W[UT08W[U8]]]]]]]()
        out.push("recursive-interface-that-reorders-its-type-arguments", u.name_ut08())

        match u
        | let t: UT08T[UT08W[UT08W[UT08W[UT08W[UT08W[UT08W[U8]]]]]], UT08W[UT08W[UT08W[U8]]], UT08W[U8]] =>
          out.push("recursive-interface-that-reorders-its-type-arguments", t.m0_ut08().m1_ut08().m2_ut08().name_ut08())
        else
          out.push("recursive-interface-that-reorders-its-type-arguments", "not a T")
        end
      else
        out.push("recursive-interface-that-reorders-its-type-arguments", "not an L (2)")
      end
    else
      out.push("recursive-interface-that-reorders-its-type-arguments", "not an L (1)")
    end

type _UT09Tree is (_UT09Leaf | Array[_UT09Tree])

class _UT09Leaf
  let value: I32
  new create(v: I32) =>
    value = v

primitive UT09Run
  fun apply(out: _SyncOut) =>
    let inner: Array[_UT09Tree] = Array[_UT09Tree]
    inner.push(_UT09Leaf(1))
    inner.push(_UT09Leaf(2))

    let outer: Array[_UT09Tree] = Array[_UT09Tree]
    outer.push(inner)
    outer.push(_UT09Leaf(4))
    outer.push(_UT09Leaf(8))

    let t: _UT09Tree = outer
    out.exit("recursive-type-alias-mutual-construction", _sum(t))

  fun _sum(t: _UT09Tree): I32 =>
    match t
    | let l: _UT09Leaf => l.value
    | let arr: Array[_UT09Tree] =>
      var total: I32 = 0
      for child in arr.values() do
        total = total + _sum(child)
      end
      total
    end

class UT10C
  var x: U64
  new create(x': U64) => x = x'

type UT10Pair is ((U64, UT10C ref) | (U64, UT10C box))
type UT10Opt[A] is ((U64, A) | (U64, UT10C box))

trait UT10T
  fun f_ut10(p: UT10Pair): UT10Pair
  fun g(p: UT10Pair): UT10Pair => (p._1 + 10, p._2)

class UT10K is UT10T
  let p1: UT10Pair = (1, UT10C(2))
  var p2: UT10Opt[UT10C ref] = (3, UT10C(4))
  fun f_ut10(p: UT10Pair): UT10Pair => (p._1, p._2)
  fun h(): UT10Pair => p1
  fun ref s(p: UT10Opt[UT10C ref]): UT10Opt[UT10C ref]^ => p2 = p

interface UT10I
  fun f_ut10(p: (U64, UT10C box)): (U64, UT10C box)

class UT10G[A]
  var a: A
  new create(a': A) => a = consume a'
  fun ref swap(b: A): A^ => a = consume b
  fun peek(): this->A! => a

class UT10Main
  let _out: _SyncOut
  new create(out: _SyncOut) =>
    _out = out
    let k: UT10K = UT10K
    let t: UT10T = k
    let i: UT10I = k
    let p: UT10Pair = (5, UT10C(6))
    show(p)
    show(t.f_ut10(p))
    show(t.g(p))
    show(i.f_ut10(p))
    show(k.h())
    show(k.s((7, UT10C(8))))
    show(k.p2)
    var v: UT10Pair = p
    v = (9, UT10C(10))
    show(v)
    let g = UT10G[UT10Pair](p)
    show(g.swap(v))
    show(g.peek())
    let l = {(q: UT10Pair): UT10Pair => q }
    show(l(p))
    let m: (UT10Pair | None) = p
    match m
    | let q: UT10Pair => show(q)
    | None => _out.push("redundant-union-alias-in-declared-types", "none")
    end
    (let n: U64, let c: UT10C box) = p
    show((n, c))
    let o = object is UT10T
      let q: UT10Pair = (11, UT10C(12))
      fun f_ut10(p: UT10Pair): UT10Pair => q
    end
    show(o.f_ut10(p))
    let part = k~f_ut10(p)
    show(part())
    let arr: Array[UT10Pair] = [p; v]
    for e in arr.values() do show(e) end

  fun ref show(p: UT10Pair) =>
    _out.push("redundant-union-alias-in-declared-types", p._1.string() + " " + p._2.x.string())

primitive UT10Run
  fun apply(out: _SyncOut) =>
    UT10Main(out)

class UT11C
  let n: U8 = 4

class UT11Box[A]
  let v: A
  new create(v': A) => v = consume v'
  fun get(): this->A => v

type UT11F is ({(U8): U8} val | {(U8): U8} box)
type UT11Two[X] is ((X, U8) | (UT11C box, U8))

primitive UT11Size
  fun apply(xs: Array[(UT11C ref | UT11C box)]): USize => xs.size()

primitive UT11Run
  fun apply(out: _SyncOut) =>
    let f = UT11Box[UT11F]({(x) => x + 1})
    out.push("redundant-union-as-expected-type", "lambda " + f.get()(4).string())

    let a = UT11Box[(Array[U8] val | Array[U8] box)]([1; 2])
    out.push("redundant-union-as-expected-type", "array " + a.get().size().string())

    let t = UT11Box[UT11Two[UT11C ref]]((UT11C, 5))
    out.push("redundant-union-as-expected-type", "element " + t.get()._2.string())
    (let c, let m) = t.get()
    out.push("redundant-union-as-expected-type", "elements " + (c.n + m).string())

    let b: UT11C box = UT11C
    out.push("redundant-union-as-expected-type", "as " + UT11Size([as (UT11C ref | UT11C box): b]).string())

class UT12C

type UT12Either is (UT12C ref | UT12C box)

primitive UT12Kind[A: Any #any]
  fun apply(): String => iftype A <: UT12C box then "box" else "union" end

class UT12G[A: Any #any = (UT12C ref | UT12C box)]
  new create() => None
  fun kind(): String => UT12Kind[A]()

class UT12H[A: Any #any = UT12Either]
  new create() => None
  fun kind(): String => UT12Kind[A]()

primitive UT12M
  fun kind[A: Any #any = (UT12C ref | UT12C box)](): String => UT12Kind[A]()

primitive UT12Run
  fun apply(out: _SyncOut) =>
    let g: UT12G = UT12G
    out.push("redundant-union-in-default-type-argument", "class " + g.kind())
    let h: UT12H[(UT12C ref | UT12C box)] = UT12H
    out.push("redundant-union-in-default-type-argument", "class with alias " + h.kind())
    out.push("redundant-union-in-default-type-argument", "method " + UT12M.kind())
    out.push("redundant-union-in-default-type-argument", "written out " + UT12M.kind[(UT12C ref | UT12C box)]())
    out.push("redundant-union-in-default-type-argument", "only a box " + UT12M.kind[UT12C box]())

trait UT13N
  fun num(): U8

class UT13C is UT13N
  let n: U8 = 7
  fun num(): U8 => n

trait UT13G[T: UT13N #read]
  fun f(t: T): ((T, U8) | (UT13N box, U8)) => (t, 9)
  fun g(x: ((T, U8) | (UT13N box, U8))): U8 =>
    match x
    | (let a: UT13N box, let b: U8) => a.num() + b
    end

class UT13Q is UT13G[UT13C ref]
class UT13R is UT13G[(UT13C ref | UT13N box)]

primitive UT13Run
  fun apply(out: _SyncOut) =>
    let q: UT13Q = UT13Q
    let gq: UT13G[UT13C ref] = q
    (let a, let b) = q.f(UT13C)
    out.push("redundant-union-in-provided-method", a.num().string() + b.string())
    out.push("redundant-union-in-provided-method", q.g(gq.f(UT13C)).string() + " " + gq.g(q.f(UT13C)).string())
    out.push("redundant-union-in-provided-method", q.g((UT13C, 3)).string() + " " + gq.g((UT13C, 4)).string())

    let r: UT13R = UT13R
    let gr: UT13G[(UT13C ref | UT13N box)] = r
    (let c, let d) = r.f(UT13C)
    out.push("redundant-union-in-provided-method", c.num().string() + d.string())
    out.push("redundant-union-in-provided-method", r.g(gr.f(UT13C)).string() + " " + gr.g(r.f(UT13C)).string())

    let l = {(q': UT13Q box): U8 => (let i, let j) = q'.f(UT13C); i.num() + j }
    out.push("redundant-union-in-provided-method", l(q).string())

class UT14C

type UT14OrBox[A] is (A | UT14C box)

class UT14Box[A]
  let _a: A
  new create(a: A) => _a = consume a
  fun ref pair(): (A!, U8) => (_a, 1)
  fun ref through_alias(): (UT14OrBox[A!], U8) => (_a, 2)
  fun ref written_out(): ((A! | UT14C box), U8) => (_a, 3)

primitive UT14Run
  fun apply(out: _SyncOut) =>
    let b = UT14Box[(UT14C ref | UT14C box)](UT14C)
    let local: ((UT14C ref | UT14C box), U8) = b.pair()
    (let c, let n) = b.pair()
    var all = [b.pair()]
    all = [local]
    all = [(c, n)]
    let from_parts = [(c, n)]
    all = from_parts
    all = [b.through_alias()]
    let aliased = [b.through_alias()]
    all = aliased
    let written = [b.written_out()]
    all = written
    for (_, i) in all.values() do out.push("redundant-union-in-tuple-of-value", i.string()) end

class UT15C
  let n: U8 = 7

class UT15Box[A: Any #any]
  let v: A
  new create(v': A) => v = consume v'
  fun get(): this->A => v

type UT15M[A] is (A | U8 box)

type UT15One is (None | Array[UT15One])
type UT15Two is (None | Array[(None | Array[UT15Two])])
type UT15Three is (None | Array[(None | Array[(None | Array[UT15Three])])])

// Do not reorder: keep UT15Run before UT15Z so ponyc checks field and method
// uses before UT15Z is declared.
primitive UT15Run
  fun apply(out: _SyncOut) =>
    let words = Array[(U64 | U64 box)]
    let words': Array[(U64 box | U64)] = words
    words'.push(5)
    try out.push("redundant-union-in-type-argument", "words " + words(0)?.string()) end

    let z = UT15Z
    z.numbers().push(3)
    z.pairs().push((UT15C, 4))
    try out.push("redundant-union-in-type-argument", "numbers " + z.src(2)?.string()) end
    try out.push("redundant-union-in-type-argument", "pairs " + z.src2(0)?._2.string()) end

    let literal: Array[(U8 | U8 box)] = [6; 7]
    try out.push("redundant-union-in-type-argument", "literal " + literal(1)?.string()) end

    out.push("redundant-union-in-type-argument", "box " + UT15Box[(U8 | U8 box)](4).get().string())
    out.push("redundant-union-in-type-argument", "alias " + UT15Box[UT15M[U8]](5).get().string())

    let one = Array[(UT15One, U8)]
    let either: Array[((UT15Two, U8) | (UT15Three, U8))] = one
    either.push((None, 8))
    try out.push("redundant-union-in-type-argument", "either " + one(0)?._2.string()) end

class UT15Z
  let src: Array[(U8 | U8 box)] = [1; 2]
  let src2: Array[((UT15C ref, U8) | (UT15C box, U8))] =
    Array[((UT15C ref, U8) | (UT15C box, U8))]
  new create() => None
  fun ref numbers(): Array[(U8 box | U8)] => src
  fun ref pairs(): Array[((UT15C ref, U8) | (UT15C box, U8))] => src2

trait UT16Provided
  fun pairs(): Array[((USize, USize) | (USize, USize))] => [(9, 9); (1, 2)]

trait UT16HasLiteral
  fun sum(): USize =>
    let literal = object
      fun sum(): USize => try let t = pairs()(1)?; t._1 + t._2 else 99 end
      fun pairs(): Array[((USize, USize) | (USize, USize))] => [(9, 9); (3, 4)]
    end
    literal.sum()

class UT16Inherits is UT16HasLiteral

trait box UT16Sum
  fun sum(): USize

primitive UT16Run
  fun apply(out: _SyncOut) =>
    let later = object
      fun sum(): USize => try (let a, let b) = pairs()(1)?; a + b else 99 end
      fun pairs(): Array[((USize, USize) | (USize, USize))] => [(9, 9); (5, 6)]
    end
    out.push("repeated-tuple-in-object-literal-signature", "later " + later.sum().string())

    let provided = object is UT16Provided end
    try
      (let a, let b) = provided.pairs()(1)?
      out.push("repeated-tuple-in-object-literal-signature", "provided " + (a + b).string())
    end

    let calls = object is UT16Provided
      fun sum(): USize => try let t = pairs()(1)?; t._1 + t._2 else 99 end
    end
    out.push("repeated-tuple-in-object-literal-signature", "calls provided " + calls.sum().string())

    out.push("repeated-tuple-in-object-literal-signature", "in provided method " + UT16Inherits.sum().string())
    out.push("repeated-tuple-in-object-literal-signature", "in default argument " + default().string())
    out.push("repeated-tuple-in-object-literal-signature", "around it in default argument " + around().string())

  fun default(
    s: UT16Sum = object box is UT16Sum
      fun sum(): USize => try let t = pairs()(1)?; t._1 + t._2 else 99 end
      fun pairs(): Array[((USize, USize) | (USize, USize))] => [(9, 9); (7, 8)]
    end)
    : USize
  =>
    s.sum()

  fun around(n: USize = (
    let literal = object
      fun pairs(): Array[((USize, USize) | (USize, USize))] => [(9, 9); (7, 9)]
    end
    try let t = literal.pairs()(1)?; t._1 + t._2 else 99 end))
    : USize
  =>
    n

trait UT17T
  fun none[B: Any val = ((U64, U64) | (U64, U64))](): Array[B] => Array[B]
class UT17K is UT17T
primitive UT17Run
  fun apply(out: _SyncOut) =>
    let k: UT17K = UT17K
    let e = k.none()
    e.push((1, 2))
    let g: Array[(U64, U64)] = e
    g.push((1, 3))
    try out.push("repeated-tuple-in-provided-default-type-argument", e(0)?._2.string()) end
    try out.push("repeated-tuple-in-provided-default-type-argument", e(1)?._2.string()) end

class UT19C
  let n: U8
  new create(n': U8) => n = n'

primitive UT19P
  fun of_iso[A: UT19C iso](c: UT19C iso): A! => consume c
  fun of_trn[A: UT19C trn](c: UT19C trn): A! => consume c
  fun of_send[A: UT19C #send](c: UT19C iso): A! => consume c
  fun viewed[A: UT19C iso](c: UT19C iso): ref->(A!) => consume c

primitive UT19Run
  fun apply(out: _SyncOut) =>
    let a = recover iso UT19C(1) end
    let a_tag: UT19C tag = a
    let a': UT19C tag = UT19P.of_iso[UT19C iso](consume a)
    out.push("return-ephemeral-as-aliased-type-param", (a_tag is a').string())

    let b: UT19C box = UT19P.of_trn[UT19C trn](recover trn UT19C(2) end)
    out.push("return-ephemeral-as-aliased-type-param", b.n.string())

    let c: UT19C val = UT19P.of_send[UT19C val](recover iso UT19C(3) end)
    out.push("return-ephemeral-as-aliased-type-param", c.n.string())

    let d = recover iso UT19C(4) end
    let d_tag: UT19C tag = d
    let d': UT19C tag = UT19P.viewed[UT19C iso](consume d)
    out.push("return-ephemeral-as-aliased-type-param", (d_tag is d').string())

trait UT20T
  fun f(p: ((None, U8) | (String, U8))): String

class val UT20C is UT20T
  fun f(p: ((UT20C val | None | String), U8)): String => "tuple " + p._2.string()

class val UT20D is UT20T
  fun f(p: ((None, U8) | (String, U8))): String => "D"

// Do not reorder: call go before d.f in apply so ponyc reaches
// UT20T.f before the parameter type of UT20C.f.
primitive UT20Run
  fun apply(out: _SyncOut) =>
    go(out, (UT20C, 7))
    let d: UT20T val = UT20D
    d.f((None, 1))

  fun go(out: _SyncOut, p: ((UT20C val | None | String), U8)) =>
    match p._1
    | let c: UT20C val =>
      let t: UT20T val = c
      out.push("tuple-parameter-through-trait-of-element-type", t.f((None, 5)))
    end

type _UT21Pair is (U64, U64)
type _UT21Middle is _UT21Pair

primitive UT21Run
  fun apply(out: _SyncOut) =>
    let arr: Array[_UT21Middle] = [(U64(1), U64(2)); (U64(3), U64(4))]
    try
      let first = arr(0)?
      let second = arr(1)?
      if ((first._1 + first._2) == 3) and ((second._1 + second._2) == 7) then
        out.exit("type-alias-chained-array-element", 1)
      end
    else
      out.exit("type-alias-chained-array-element", 2)
    end

type _UT22InnerNum is U64
type _UT22ChainedNum is _UT22InnerNum
type _UT22Pair is (_UT22ChainedNum, U64)

primitive UT22Run
  fun apply(out: _SyncOut) =>
    let a: _UT22Pair = (U64(1), U64(2))
    let boxed_equal: (_UT22Pair | None) = (U64(1), U64(2))
    let boxed_unequal: (_UT22Pair | None) = (U64(3), U64(4))

    if not (a is boxed_equal) then return end
    if a is boxed_unequal then return end

    out.exit("type-alias-chained-element-tuple-is-box", 1)

type _UT23Pair is (U64, U64)
type _UT23Middle is _UT23Pair

primitive UT23Run
  fun apply(out: _SyncOut) =>
    let p: _UT23Middle = (U64(1), U64(2))
    (let a, let b) = p
    if (a == 1) and (b == 2) then
      out.exit("type-alias-chained-tuple-destructure", 1)
    end

type _UT24Pair is (U64, U64)
type _UT24Middle is _UT24Pair

primitive UT24Sum
  fun apply(t: _UT24Middle): U64 =>
    t._1 + t._2

primitive UT24Run
  fun apply(out: _SyncOut) =>
    let p: _UT24Middle = (U64(1), U64(2))
    if UT24Sum(p) == 3 then
      out.exit("type-alias-chained-tuple-elem-access", 1)
    end

type _UT25Pair is (U64, U64)
type _UT25Middle is _UT25Pair

primitive UT25Run
  fun apply(out: _SyncOut) =>
    let a: _UT25Middle = (U64(1), U64(2))
    let b: _UT25Middle = (U64(1), U64(2))
    let c: _UT25Middle = (U64(3), U64(4))

    if not (a is b) then return end
    if a is c then return end

    let boxed_equal: (_UT25Middle | None) = (U64(1), U64(2))
    let boxed_unequal: (_UT25Middle | None) = (U64(3), U64(4))

    if not (a is boxed_equal) then return end
    if a is boxed_unequal then return end

    out.exit("type-alias-chained-tuple-is", 1)

type _UT26Inner is (U32, Array[U8] val)
type _UT26Outer is (_UT26Inner | String)

primitive UT26Run
  fun apply(out: _SyncOut) =>
    let x: _UT26Outer = (U32(10), [1; 2])
    out.exit("type-alias-nested-tuple-antecedent", 1)

type _UT27Pair is (Array[U8] val, U8)

primitive UT27Run
  fun apply(out: _SyncOut) =>
    let p: _UT27Pair = ([1; 2], 3)
    out.exit("type-alias-tuple-antecedent", 1)

type _UT28Either is (U64 | String)

primitive UT28Run
  fun apply(out: _SyncOut) =>
    let x: _UT28Either = U64(42)
    let y = x
    match y
    | let n: U64 => if n == 42 then out.exit("type-alias-union-infer", 1) end
    | let _: String => None
    end

class UT29Holder[A]
  let n: USize
  new create(n': USize) => n = n'

class UT29C
  fun f(x: UT29Holder[this->String ref] ref): USize => x.n + 10
  fun g[A: UT29Holder[this->String ref] ref](a: A): USize => a.n + 100
  fun v(x: UT29Holder[this->String ref] ref): USize => x.n + 1000

class UT29D
  fun f(x: UT29Holder[String ref] ref): USize => x.n + 20
  fun g[A: UT29Holder[String ref] ref](a: A): USize => a.n + 200
  fun v(x: UT29Holder[String val] ref): USize => x.n + 2000

primitive UT29Calls
  fun generic[A: (UT29C ref | UT29D ref)](a: A): USize => a.f(UT29Holder[String ref](5))

class UT29Main
  var _failed: I32 = 0
  var _count: I32 = 0

  new create(out: _SyncOut) =>
    let c: (UT29C ref | UT29D ref) = UT29C
    let d: (UT29C ref | UT29D ref) = UT29D
    check(c.f(UT29Holder[String ref](1)) == 11)
    check(d.f(UT29Holder[String ref](2)) == 22)
    check(c.g[UT29Holder[String ref] ref](UT29Holder[String ref](3)) == 103)
    check(d.g[UT29Holder[String ref] ref](UT29Holder[String ref](4)) == 204)

    let cv: (UT29C val | UT29D val) = recover UT29C end
    let dv: (UT29C val | UT29D val) = recover UT29D end
    check(cv.v(UT29Holder[String val](1)) == 1001)
    check(dv.v(UT29Holder[String val](2)) == 2002)

    check(UT29Calls.generic[(UT29C ref | UT29D ref)](c) == 15)
    check(UT29Calls.generic[(UT29C ref | UT29D ref)](d) == 25)
    check(UT29Calls.generic[UT29D ref](UT29D) == 25)

    let f = c~f()
    check(f(UT29Holder[String ref](7)) == 17)

    out.exit("union-method-for-one-receiver-capability", if _failed == 0 then 100 else _failed end)

  fun ref check(ok: Bool) =>
    _count = _count + 1
    if (not ok) and (_failed == 0) then _failed = _count end

primitive UT29Run
  fun apply(out: _SyncOut) =>
    UT29Main(out)

type UT30OrBox[A] is (A | U8 box)

primitive UT30IsBox
  fun apply[A: Any #read](): Bool =>
    iftype A <: U8 box then true else false end

class UT30Pick[A: Any #read, B: Any #read]
  fun name(): (U64 | String) => U64(7)
  fun name(): String iftype A <: B => "narrow"

primitive UT30Run
  fun apply(out: _SyncOut) =>
    let name: String = UT30Pick[U8, UT30OrBox[U8]].name()

    if not UT30IsBox[UT30OrBox[U8]]() and UT30IsBox[U8 box]() and (name == "narrow") then
      out.exit("union-of-one-machine-word-in-iftype", 1)
    end

trait val UT31T
  fun f(x: (U8 ref | U8 val)): U8 box

class val UT31C is UT31T
  fun f(x: U8 box): (U8 ref | U8 val) => x + 1

primitive UT31Run
  fun apply(out: _SyncOut) =>
    if local_variable() and float() and bool() and tuple() and method() then
      out.exit("union-of-one-number-type", 1)
    end

  fun local_variable(): Bool =>
    let x: (U8 ref | U8 val) = U8(1)
    let y: U8 box = x
    y == 1

  fun float(): Bool =>
    let x: (F64 ref | F64 val) = F64(1.5)
    let y: F64 box = x
    y == 1.5

  fun bool(): Bool =>
    let x: (Bool ref | Bool val) = true
    let y: Bool box = x
    y == true

  fun tuple(): Bool =>
    let x: ((U8 ref | U8 val), U16) = (U8(2), 3)
    let y: (U8 box, U16) = x
    (y._1 == 2) and (y._2 == 3)

  fun method(): Bool =>
    let t: UT31T = UT31C
    t.f(U8(4)) == 5

primitive UT32Run
  fun apply(out: _SyncOut) =>
    let lit = [({(s: String): String => s + "1" }, {(s: String): String => s + "2" })
               ({(s: String): String => s + "3" }, {(s: String): String => s + "4" })
               ({(s: String): String => s + "5" }, {(s: String): String => s + "6" })]

    var result = String()
    for (la, lb) in lit.values() do
      result = result + la("a") + lb("b")
    end

    if result == "a1b2a3b4a5b6" then
      out.exit("union-of-tuples-destructure", 1)
    end

class UT33Z is UT33T[U8]

primitive UT33Run
  fun apply(out: _SyncOut) =>
    let a: Array[(U8, U8)] = UT33Z.mk((5, 6))
    let t: UT33T[U8] = UT33Z
    let b: Array[(U8, U8)] = t.mk((5, 7))
    try out.push("union-of-tuples-stored-in-place-inherited", a(0)?._2.string() + " " + b(0)?._2.string()) end

trait UT33T[A: Any val]
  fun mk(q: (U8, U8)): Array[((A, U8) | (U8, U8))] =>
    let x = Array[((A, U8) | (U8, U8))]
    x.push(q)
    x

interface val UT34S[A: Any #share]
  fun next_ut34(): A

interface val UT34T[A: Any #share]
  fun next_ut34(): A

type UT34S3 is UT34S[UT34S[UT34S[U8]]]
type UT34T3 is UT34T[UT34T[UT34T[U8]]]
type UT34S5 is UT34S[UT34S[UT34S3]]
type UT34M5 is UT34S[UT34S[UT34T3]]
type UT34T5 is UT34T[UT34T[UT34T3]]

class val UT34C[A: Any #share]
  let _a: A
  new val create(a: A) => _a = a
  fun next_ut34(): A => _a

primitive UT34P
  fun apply[X: Any val](x: X): Array[(X | (UT34M5, U32))] =>
    [as (X | (UT34M5, U32)): x]

primitive UT34Run
  fun apply(out: _SyncOut) =>
    let s3: UT34S3 = UT34C[UT34S[UT34S[U8]]](UT34C[UT34S[U8]](UT34C[U8](1)))
    let s5: UT34S5 = UT34C[UT34S[UT34S3]](UT34C[UT34S3](s3))
    let a = UT34P[(UT34S5, U32)]((s5, 77))
    let b: Array[((UT34S5, U32) | (UT34T5, U32))] = a
    let c: Array[(UT34T5, U32)] = b
    try
      match b(0)?
      | (_, let n: U32) => out.push("union-of-tuples-stored-in-place-nested-interfaces", n.string())
      end
      out.push("union-of-tuples-stored-in-place-nested-interfaces", c(0)?._2.string())
      out.push("union-of-tuples-stored-in-place-nested-interfaces", c(0)?._1.next_ut34().next_ut34().next_ut34().next_ut34().next_ut34().string())
    end

class UT35C
  new iso create() => None

interface val UT35Need
  fun f_ut35(): UT35C iso

class val UT35K[A: Any #any*]
  new val create() => None
  fun f_ut35(): A! => f_ut35()

primitive UT35Push
  fun apply[X: Any val, T: Any val](a: Array[(X | T)], x: X) => a.push(x)

primitive UT35First
  fun apply[X: Any val, T: Any val](x: X) =>
    UT35Push[X, T](Array[(X | T)], x)

primitive UT35Second
  fun apply(out: _SyncOut) =>
    let a = Array[(UT35Need, U32)]
    UT35Push[(UT35K[UT35C iso^], U32), (UT35Need, U32)](a, (UT35K[UT35C iso^], 22))
    try out.push("union-of-tuples-types-that-differ-in-ephemerality-in-signature", a(0)?._2.string()) end

primitive UT35Both
  fun apply[X: Any val](x: X): Array[(X | (UT35Need, U32))] =>
    let a = Array[(X | (UT35Need, U32))]
    a.push(x)
    a

primitive UT35Run
  fun apply(out: _SyncOut) =>
    UT35First[(UT35K[UT35C iso], U32), (UT35Need, U32)]((UT35K[UT35C iso], 11))
    UT35Second(out)
    let a = UT35Both[(UT35K[UT35C iso], U32)]((UT35K[UT35C iso], 11))
    let b = UT35Both[(UT35K[UT35C iso^], U32)]((UT35K[UT35C iso^], 22))
    out.push("union-of-tuples-types-that-differ-in-ephemerality-in-signature", (a.size() + b.size()).string())

primitive UT36Run
  fun apply(out: _SyncOut) =>
    try _create_tuple()._2 as Bool end
    out.exit("union-value-for-tuple-return-type", 0)

  fun _create_tuple(): (U32, (Bool | None)) =>
    let x: ((U32, Bool) | (U32, None)) = (1, true)
    x

primitive UT37Continue
primitive UT37NeedMore
primitive UT37E1
primitive UT37E2
type UT37Err is (UT37E1 | UT37E2)

class UT37Parser
  fun deliver(n: USize): (UT37Continue | UT37NeedMore | UT37Err) =>
    if n == 0 then UT37Continue elseif n == 1 then UT37E2 else UT37NeedMore end

  fun parse(n: USize): (UT37Continue | UT37NeedMore | UT37Err) =>
    match \exhaustive\ deliver(n)
    | UT37Continue => None
    | let r: (UT37NeedMore | UT37Err) => return r
    end
    UT37Continue

primitive UT37Run
  fun apply(out: _SyncOut) =>
    match UT37Parser.parse(1)
    | UT37E2 => out.push("union-written-with-alias-in-match-capture", "E2")
    else out.push("union-written-with-alias-in-match-capture", "other")
    end

type UT38Bytes is (Array[U8] val | Array[U8] box)
type UT38Pair is ((String val, USize) | (String box, USize))
type UT38Add is ({(U16): U16} val | {(U16): U16} box)
type UT38Same[A] is A
type UT38OrBox[A] is (A | Array[U8] box)

class UT38Holder
  let pair: UT38Same[UT38Pair]
  new create() => pair = ("x", 2)

primitive UT38Run
  fun apply(out: _SyncOut) =>
    let bytes: UT38Same[UT38Bytes] = [1; 2]
    var sum: U8 = 0
    for b in bytes.values() do sum = sum + b end
    out.push("value-of-generic-alias-of-redundant-union", "sum " + sum.string())

    let either: UT38OrBox[Array[U8] val] = [3; 4]
    out.push("value-of-generic-alias-of-redundant-union", "either " + either.size().string())

    (let text, let number) = UT38Holder.pair
    out.push("value-of-generic-alias-of-redundant-union", "pair " + (text.size() + number).string())

    let add: UT38Same[UT38Add] = {(x) => x + 1}
    out.push("value-of-generic-alias-of-redundant-union", "add " + add(4).string())

primitive UT39P1
primitive UT39P2
primitive UT39P3
primitive UT39R1
primitive UT39R2

interface UT39J
  fun f_ut39(): UT39J
  fun o_ut39(): I32

interface UT39I[X, Y]
  fun f_ut39(): UT39I[Y, X]
  fun o_ut39(): I32

class UT39Q[A, B, C]
  let _n: I32
  new create(n: I32) => _n = n
  fun f_ut39(): UT39Q[B, C, A] => UT39Q[B, C, A](_n + 1)
  fun o_ut39(): I32 => _n

primitive UT39G
  fun g[T: UT39J](t: T): UT39I[UT39R1, UT39R2] => t

primitive UT39Run
  fun apply(out: _SyncOut) =>
    let i: UT39I[UT39R1, UT39R2] = UT39G.g[UT39Q[UT39P1, UT39P2, UT39P3]](UT39Q[UT39P1, UT39P2, UT39P3](1))
    out.exit("value-through-interface-constraint-as-interface", i.f_ut39().o_ut39())

// `(U64 | U64 box)` and `U64 box` are equal as types of a value, but a type
// argument keeps both members. The value has to be right wherever it goes.
class UT40C
  let n: U64
  new create(n': U64) => n = n'
  fun get(): U64 => n
  fun eq(that: UT40C box): UT40Bool => n == that.n

type UT40Num is (U64 | U64 box)
type UT40Obj is (UT40C ref | UT40C box)
type UT40Bool is (Bool | Bool box)

class UT40Box[A: Any #any]
  var a: A
  new create(a': A) => a = consume a'

class UT40Fields
  var num: UT40Num = 7
  var obj: UT40Obj = UT40C(8)
  let tuple: (UT40Num, UT40Obj) = (9, UT40C(10))
  new create() => None
  fun sum(): U64 =>
    num.u64() + obj.get() + tuple._1.u64() + tuple._2.get()
  fun ref set(num': UT40Num, obj': UT40Obj) =>
    num = num'
    obj = obj'

interface UT40I
  fun num(x: UT40Num): UT40Num
  fun pair(x: (UT40Num, U8)): (UT40Num, U8)

class UT40Impl is UT40I
  fun num(x: U64 box): U64 => x.u64() + 3
  fun pair(x: (U64 box, U8)): (U64, U8) => (x._1.u64() + 4, x._2)

class val UT40Pattern
  fun eq(that: (UT40Num, U8)): Bool => that._1.u64() == that._2.u64()

primitive UT40P
  fun both(x: UT40Num): U64 => x.u64() + 1
  fun short(x: U64 box): U64 => x.u64() + 2
  fun result(): UT40Num => 100
  fun default(x: UT40Num = 55): U64 => x.u64()
  fun generic[A: Any #any](a: A): A => consume a

primitive UT40Run
  fun apply(out: _SyncOut) =>
    let name = "stated-union-as-an-implied-type-argument"
    let a: (U64 | U64 box) = 1000
    let b = a
    let short: U64 box = b
    out.push(name, "calls " + ", ".join([
      UT40P.both(a); UT40P.both(b); UT40P.short(b); short.u64()
      UT40P.both(UT40P.result()); UT40P.default()
      UT40P.generic(a).u64()].values()))

    let obj: (UT40C ref | UT40C box) = UT40C(5)
    let fields = UT40Fields
    out.push(name, "fields " + fields.sum().string())
    fields.set(a, obj)
    out.push(name, "fields " + fields.sum().string())

    let box_a: UT40Box[(U64 | U64 box)] = UT40Box(a)
    let box_obj: UT40Box[(UT40C ref | UT40C box)] = UT40Box(obj)
    let box_field = UT40Box(fields.num)
    out.push(name, "boxes " + ", ".join([
      box_a.a.u64(); box_obj.a.get(); box_field.a.u64()
      UT40P.both(box_a.a)].values()))
    box_a.a = 77
    out.push(name, "boxes " + UT40P.short(box_a.a).string())

    var sum: U64 = 0
    for x in [a; b; box_a.a].values() do sum = sum + x.u64() end
    for x in [obj; obj].values() do sum = sum + x.get() end
    out.push(name, "arrays " + sum.string())

    let tuple = (a, obj)
    (let first, let second) = tuple
    out.push(name, "tuples " + ", ".join([
      tuple._1.u64(); tuple._2.get(); first.u64(); second.get()].values()))

    let captures = {(): U64 => a.u64() + obj.get()}
    let takes = {(x: (U64 | U64 box)): U64 => x.u64() * 2}
    out.push(name, "lambdas " + captures().string() + ", " + takes(4).string())

    let any: Any box = a
    let from_any: U64 = match any | let n: U64 box => n.u64() else 0 end
    let maybe: (UT40Num | None) = b
    let from_maybe: U64 = match maybe | let n: UT40Num => n.u64() else 0 end
    let five = UT40C(5)
    let from_eq: U64 = match UT40C(5) | five => 1 else 0 end
    out.push(name, "match " + ", ".join([
      from_any; from_maybe; from_eq].values()))

    let pair: ((UT40Num, U8) | None) = (a, 7)
    let parts: U64 = match pair
    | (let n: UT40Num, let u: U8) => n.u64() - u.u64()
    else
      0
    end
    let same: UT40Pattern = UT40Pattern
    let equal: (UT40Num, U8) = (9, 9)
    let from_pattern: U64 = match equal | same => 1 else 0 end
    let not_equal: (UT40Num, U8) = (a, 9)
    let from_other: U64 = match not_equal | same => 1 else 0 end
    out.push(name, "match-tuple " + ", ".join([
      parts; from_pattern; from_other].values()))

    let tuple_box: UT40Box[(UT40Num, U8)] = UT40Box[(UT40Num, U8)]((a, 1))
    let first_read = tuple_box.a._1.u64()
    tuple_box.a = (2, 3)
    out.push(name, "tuple-box " + ", ".join([
      first_read; tuple_box.a._1.u64(); tuple_box.a._2.u64()].values()))

    let through: UT40I = UT40Impl
    (let r1, let r2) = through.pair((a, 6))
    out.push(name, "interface " + ", ".join([
      through.num(a).u64(); r1.u64(); r2.u64()].values()))

    let chained = a.>u64()
    let chained_obj: UT40Box[UT40Obj] = UT40Box(obj.>get())
    out.push(name, "chain " + chained.string() + ", " +
      chained_obj.a.get().string())

    let yes: (Bool | Bool box) = true
    var i: U64 = 0
    while (if i < 5 then yes else obj == UT40C(6) end) do i = i + 1 end
    out.push(name, "conditions " + i.string())

class UT41X

interface val UT41MakesIso
  fun f(): UT41X iso

interface val UT41MakesUnique
  fun f(): UT41X iso^

// A UT41MakesIso isn't a UT41MakesUnique, so number() gives a U8 for it.
interface val UT41Choose[A: Any val]
  fun number(): String iftype A <: UT41MakesUnique

  fun number(): U8 iftype A <: Any val

  fun number(): (U8 | String)

interface val UT41HasU8
  fun number(): U8

interface val UT41TakesChoose
  fun take(a: UT41Choose[UT41MakesIso]): UT41X iso^

interface val UT41TakesU8
  fun take(a: UT41HasU8): UT41X iso^

type UT41Wide is @{(UT41Choose[UT41MakesIso]): UT41X iso^}
type UT41Narrow is @{(UT41Choose[UT41MakesIso]): UT41X iso}
type UT41Same is @{(UT41HasU8): UT41X iso}
type UT41DeepWide is @{(UT41TakesChoose): UT41X iso^}
type UT41DeepNarrow is @{(UT41TakesU8): UT41X iso}
type UT41DeepUnique is @{(UT41TakesU8): UT41X iso^}

// Like UT41Choose, but the guard is about a trn. A UT41MakesTrn gives a U8.
interface val UT41Pick[A: Any val]
  fun number(): String iftype A <: UT41MakesTrnUnique

  fun number(): U8 iftype A <: Any val

  fun number(): (U8 | String)

interface val UT41MakesTrn
  fun f(): UT41X trn

interface val UT41MakesTrnUnique
  fun f(): UT41X trn^

type UT41ByArg1 is @{(UT41Choose[UT41MakesIso]): UT41X trn^}
type UT41ByArg2 is @{(UT41Choose[UT41MakesUnique]): UT41X trn}
type UT41ByArg3 is @{(UT41Pick[UT41MakesTrn]): UT41X trn^}

type UT41ByUnique is @{(UT41Choose[UT41MakesUnique]): U8}
type UT41ByIso is @{(UT41Choose[UT41MakesIso]): U8}

interface val UT41HasString
  fun number(): String

primitive UT41Five
  fun number(): U8 => 5

primitive UT41Text
  fun number(): String => "text"

type UT41Either is
  ((@{(UT41HasU8): U8}, UT41X ref) | (@{(UT41HasString): U8}, UT41X tag))

// The two unions in each `change` are one type, so an array of the one has to
// store its elements like an array of the other.
primitive UT41Run
  fun apply(out: _SyncOut) =>
    let same: UT41Same = @{(x: UT41HasU8): UT41X iso => recover UT41X end }
    let first: Array[((UT41Wide, U8) | (UT41Narrow, U8))] = [
      (same, 1); (same, 2)]
    let first_changed = change(first)
    let first_ok =
      try
        (first_changed(0)? is (same, U8(1))) and
          (first_changed(1)? is (same, U8(2)))
      else
        false
      end

    let deep: UT41DeepNarrow =
      @{(x: UT41TakesU8): UT41X iso => recover UT41X end }
    let second: Array[((U8, UT41DeepNarrow) | (U8, UT41DeepWide))] = [
      (1, deep); (2, deep)]
    let second_changed = change_deep(second)
    let second_ok =
      try
        (second_changed(0)? is (U8(1), deep)) and
          (second_changed(1)? is (U8(2), deep))
      else
        false
      end

    // No tuple includes the other one here. The type arguments of the first two
    // lambda types differ only in a ^, but number() has different results. If the
    // type arguments counted as equal, this union would be stored in place.
    let by_arg: UT41ByArg1 =
      @{(x: UT41Choose[UT41MakesIso]): UT41X trn^ => recover trn UT41X end }
    let third: Array[((UT41ByArg1, U8) | (UT41ByArg2, U8))] = [
      (by_arg, 1); (by_arg, 2)]
    let third_changed = change_by_arg(third)
    let third_ok =
      try
        (third_changed(0)? is (by_arg, U8(1))) and
          (third_changed(1)? is (by_arg, U8(2)))
      else
        false
      end

    out.push("union-of-tuples-with-iftype-guard-about-ephemerality",
      ", ".join([first_ok; second_ok; third_ok].values()))

    let by_iso: (UT41ByIso, UT41X) =
      (@{(x: UT41HasU8): U8 => x.number() + 1 }, UT41X)
    let by_unique: (UT41ByUnique, UT41X) =
      (@{(x: UT41HasString): U8 => x.number().size().u8() }, UT41X)
    out.push("union-of-tuples-with-iftype-guard-about-ephemerality",
      which(by_iso) + ", " + which(by_unique))

  fun which(x: UT41Either): String =>
    match x
    | (let f: @{(UT41HasU8): U8}, let _: UT41X ref) =>
      "U8 " + f(UT41Five).string()
    | (let f: @{(UT41HasString): U8}, let _: UT41X tag) =>
      "String " + f(UT41Text).string()
    end

  fun change(a: Array[((UT41Wide, U8) | (UT41Narrow, U8))])
    : Array[((UT41Wide, U8) | (UT41Same, U8))]
  =>
    a

  fun change_deep(a: Array[((U8, UT41DeepNarrow) | (U8, UT41DeepWide))])
    : Array[((U8, UT41DeepWide) | (U8, UT41DeepNarrow) | (U8, UT41DeepUnique))]
  =>
    a

  fun change_by_arg(a: Array[((UT41ByArg1, U8) | (UT41ByArg2, U8))])
    : Array[((UT41ByArg3, U8) | (UT41ByArg2, U8))]
  =>
    a
