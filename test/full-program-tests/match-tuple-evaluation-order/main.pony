primitive Tag

interface Marker

class Foo
  var v: U32

  new create(v': U32) => v = v'

class Bar
  new create() => None

class TagA
  new create() => None
  fun box eq(that: TagA box): Bool => true

class TagB
  new create() => None

class \nosupertype\ NoSup
  new create() => None

class MatchAny
  let _out: OutStream
  let _label: String

  new create(out: OutStream, label: String) =>
    _out = out
    _label = label

  fun box eq(that: Any box): Bool =>
    _out.print(_label)
    true

class MatchTag
  let _out: OutStream
  let _label: String

  new create(out: OutStream, label: String) =>
    _out = out
    _label = label

  fun box eq(that: Any tag): Bool =>
    _out.print(_label)
    true

class UnconvProbe
  let _out: OutStream
  let _label: String

  new create(out: OutStream, label: String) =>
    _out = out
    _label = label

  fun box eq(that: ((U64, Bool) | (None, Bool))): Bool =>
    _out.print(_label)
    true

struct PairStruct
  var n: U32 = 42

type PairInner[A: Any #read] is (U32, A)
type PairOuter[A: Any #read] is PairInner[A]
type UnionTupleAlias[A: Any val] is ((U32, A) | String)

trait NarrowSrc
  fun make(): (U32, (String | Bool))

class NarrowBool is NarrowSrc
  fun make(): (U32, Bool) => (1, true)

trait ExSrc
  fun make(): (Tag, (U32 | String))

class ExU32 is ExSrc
  fun make(): (Tag, U32) => (Tag, 9)

class Holder[A: Any val]
  let _p: (U32, A)

  new create(p: (U32, A)) => _p = p

  fun box run(out: OutStream) =>
    match _p
    | (Helpers.u32(out, "va:0", 1), let s: String) =>
      out.print("va:body:" + s)
    else
      out.print("va:else")
    end

class HolderBox[A: Any #read]
  let _p: (U32, A)

  new create(p: (U32, A)) => _p = p

  fun box run(out: OutStream, label: String) =>
    match _p
    | (Helpers.u32(out, label + ":0", 1), let f: Foo box) =>
      out.print(label + ":body:" + f.v.string())
    else
      out.print(label + ":else")
    end

class HolderAny[A: Any #read]
  let _p: PairOuter[A]

  new create(p: PairOuter[A]) => _p = p

  fun box run(out: OutStream, label: String) =>
    match _p
    | (Helpers.u32(out, label + ":0", 1), let f: Foo box) =>
      out.print(label + ":body:" + f.v.string())
    else
      out.print(label + ":else")
    end

primitive Helpers
  fun u32(out: OutStream, label: String, v: U32): U32 =>
    out.print(label)
    v

  fun flag(out: OutStream, label: String, v: Bool): Bool =>
    out.print(label)
    v

  fun tag_a(out: OutStream, label: String): TagA =>
    out.print(label)
    TagA

  fun singleton_tag(out: OutStream, label: String): Tag =>
    out.print(label)
    Tag

  fun unconv_probe(out: OutStream, label: String): UnconvProbe =>
    out.print(label + ":expr")
    UnconvProbe(out, label + ":eq")

actor Main
  let _out: OutStream

  new create(env: Env) =>
    _out = env.out

    // 1. Generic tuple: element 0 must run even when element 1 cannot match.
    _generic_tuple[U32, Bool]((1, true))
    _generic_tuple[U32, Bool]((2, true))
    _generic_tuple[U32, String]((1, "ok"))

    // 2. Generic union containing a tuple: run element 0 for tuple, skip for
    // non-tuple.
    _generic_union[U32, Bool]((1, true))
    _generic_union[U32, Bool]("str")
    _alias_union[Bool]((1, true))
    _alias_union[Bool]("str")

    // 3. Viewpoint-adapted tuple fields and chained type aliases inside fun
    // box.
    Holder[Bool]((1, true)).run(_out)
    HolderBox[Bar ref]((1, Bar)).run(_out, "vb1")
    HolderBox[Foo ref]((1, Foo(7))).run(_out, "vb2")
    HolderAny[Bar ref]((1, Bar)).run(_out, "vc1")
    HolderAny[Foo ref]((1, Foo(12))).run(_out, "vc2")

    // 4. Union narrowing: an eliminated union member does not restrict a later
    // element's capability.
    _union_narrowing((U32(1), Foo(3)))
    _union_narrowing((true, Foo(3)))

    // 5. Union of tuples whose second elements are intersections.
    _isect_elem_union((TagA, Foo(4)))
    _isect_elem_union((TagB, Foo(4)))

    // 6. Arity mismatch and non-tuple operands skip element 0.
    _generic_any[(U32, U32, U32)]("ar", (1, 2, 3))
    _generic_any[U32]("nt1", 1)
    _generic_any[String]("nt2", "hi")
    _generic_any[(U32, Bool)]("nt3", (1, true))

    // 7. Nested tuples (direct, inline union, and boxed abstract-element
    // union) plus nested shape mismatches.
    _nested_direct[Bool](((1, true), true))
    _nested_union[Bool](((1, true), true))
    _nested_union[Bool](None)
    _nested_boxed[Bool](((U32(1), true), true))
    _nested_boxed[String](((U32(1), "ok"), true))
    _nested_shape[Bool]("ns1", (1, true))
    _nested_shape[(U32, U32, U32)]("ns2", (1, (1, 2, 3)))

    // 8. Call whose concrete method returns a narrower type.
    _narrowed[NarrowBool](NarrowBool)

    // 9. Runtime type check runs before the value pattern expression, and
    // impossible value-pattern elements do not run.
    _value_pattern("hi")
    _value_pattern(U32(1))
    _value_elem_never_static[Bool]((1, true))
    _value_elem_never_dynamic[Bool]((1, true))
    _value_eq_supertype[Bool]((1, true))

    // 10. Tuple that needs another layout for the pattern, standalone and
    // inside a tuple (capture and value pattern).
    let unconv: ((U64 | None), Bool) = (U64(1), true)
    _unconv[((U64 | None), Bool)](unconv)
    _unconv_tuple[((U64 | None), Bool)]((1, unconv))
    _unconv_value_tuple[((U64 | None), Bool)]((1, unconv))

    // 11. Any val/box/iso tuple matching (match and mismatch), struct in tuple
    // in union, typed don't-care, and untyped don't-care prefix.
    _any_val((U32(1), "ok"))
    _any_val("not-tuple")
    _any_val((U32(1), U32(2), U32(3)))
    _any_val((U32(1), true))
    _any_box((TagA, Foo(6)))
    _any_iso((recover iso TagA end, recover iso Foo(8) end))
    _struct_in_tuple((U32(1), PairStruct))
    _struct_in_tuple(None)
    _typed_dontcare_dynamic[Bool]("td1", (1, true))
    _typed_dontcare_dynamic[Bar]("td2", (1, Bar))
    _untyped_dontcare_prefix[Bool]((1, (2, true)))

    // 12. Exhaustive matches with a specialized unreachable case, guard
    // omission, and unions mixing Any with nosupertype tuples.
    _exhaustive_generic[U32](5)
    _exhaustive_tuple_last[ExU32](ExU32)
    _exhaustive_tuple_first[ExU32](ExU32)
    _guard_omitted[Bool]((1, true))
    _nosup_any_val((U32(1), recover val NoSup end))
    _nosup_any_val_exhaustive((U32(1), recover val NoSup end))
    _nosup_any_box((Foo(15), NoSup))
    _nosup_any_tag((Foo(16), NoSup))
    let foo_bar: Any tag = (Foo(17), Bar)
    _nosup_any_tag(foo_bar)
    _tags_from_type_arg[Any tag]((Foo(18), Bar))
    _readable_from_type_arg[Any box]((Foo(19), Bar))
    _nosup_any_ref((Foo(18), NoSup))
    _nosup_any_iso((recover val Foo(16) end, recover val NoSup end))
    _nosup_any_val_prefix[Bool]((U32(1), true, recover val NoSup end))
    _nosup_any_box_prefix[Bar box]((Foo(15), TagA, Bar, NoSup))
    _nosup_any_ref_prefix[Bar]((Foo(18), TagA, Bar, NoSup))
    _nosup_any_iso_prefix[Bool](
      (recover val Foo(16) end, U32(3), true, recover val NoSup end))
    _nosup_any_nested_prefix[Bool](
      (U32(1), (U32(2), true, recover val NoSup end)))
    _nosup_any_tag_prefix[Bool](
      ("ok", (U32(1), true, recover iso NoSup end)))

  fun _generic_tuple[A: Any val, B: Any val](x: (A, B)) =>
    match x
    | (Helpers.u32(_out, "gt:0", 1), let s: String) =>
      _out.print("gt:body:" + s)
    else
      _out.print("gt:else")
    end

  fun _generic_union[A: Any val, B: Any val](x: ((A, B) | String)) =>
    match x
    | (Helpers.u32(_out, "gu:0", 1), let s: String) =>
      _out.print("gu:body:" + s)
    else
      _out.print("gu:else")
    end

  fun _alias_union[A: Any val](x: UnionTupleAlias[A]) =>
    match x
    | (Helpers.u32(_out, "au:0", 1), let s: String) =>
      _out.print("au:body:" + s)
    else
      _out.print("au:else")
    end

  fun _union_narrowing(x: ((U32, Foo ref) | (Bool, Foo box))) =>
    match x
    | (Helpers.u32(_out, "un:0", 1), let f: Foo ref) =>
      f.v = 9
      _out.print("un:body:" + f.v.string())
    else
      _out.print("un:else")
    end

  fun _isect_elem_union(
    x: ( (TagA ref, (Any ref & Marker ref))
       | (TagB ref, (Any box & Marker box)) ))
  =>
    match x
    | (Helpers.tag_a(_out, "iu:0"), let f: Foo ref) =>
      f.v = 11
      _out.print("iu:body:" + f.v.string())
    else
      _out.print("iu:else")
    end

  fun _generic_any[A: Any val](label: String, x: A) =>
    match x
    | (Helpers.u32(_out, label + ":0", 1), let s: String) =>
      _out.print(label + ":body:" + s)
    else
      _out.print(label + ":else")
    end

  fun _nested_direct[A: Any val](x: ((U32, A), Bool)) =>
    match x
    | ((Helpers.u32(_out, "nd:0", 1), let s: String),
      Helpers.flag(_out, "nd:1", true))
    =>
      _out.print("nd:body:" + s)
    else
      _out.print("nd:else")
    end

  fun _nested_union[A: Any val](x: (((U32, A), Bool) | None)) =>
    match x
    | ((Helpers.u32(_out, "nu:0", 1), let s: String),
      Helpers.flag(_out, "nu:1", true))
    =>
      _out.print("nu:body:" + s)
    else
      _out.print("nu:else")
    end

  fun _nested_boxed[A: Any val](x: ((((U32, A) | String), Bool) | None)) =>
    match x
    | ((Helpers.u32(_out, "nb:0", 1), let s: String),
      Helpers.flag(_out, "nb:1", true))
    =>
      _out.print("nb:body:" + s)
    else
      _out.print("nb:else")
    end

  fun _nested_shape[A: Any val](label: String, x: ((U32, A) | None)) =>
    match x
    | (Helpers.u32(_out, label + ":0", 1),
      (Helpers.u32(_out, label + ":1", 1), let s: String))
    =>
      _out.print(label + ":body:" + s)
    else
      _out.print(label + ":else")
    end

  fun _narrowed[T: NarrowSrc](src: T) =>
    match src.make()
    | (Helpers.u32(_out, "nc:0", 1), let s: String) =>
      _out.print("nc:body:" + s)
    else
      _out.print("nc:else")
    end

  fun _value_pattern(x: (U32 | String)) =>
    match x
    | Helpers.u32(_out, "vp:0", 1) =>
      _out.print("vp:body")
    else
      _out.print("vp:else")
    end

  fun _value_elem_never_static[A: Any #read](x: (U32, A)) =>
    match x
    | (Helpers.u32(_out, "vs:0", 1), Helpers.tag_a(_out, "vs:1")) =>
      _out.print("vs:body")
    else
      _out.print("vs:else")
    end

  fun _value_elem_never_dynamic[A: Any #read](x: ((U32, A) | None)) =>
    match x
    | (Helpers.u32(_out, "vd:0", 1), Helpers.tag_a(_out, "vd:1")) =>
      _out.print("vd:body")
    else
      _out.print("vd:else")
    end

  fun _value_eq_supertype[A: Any val](x: (U32, A)) =>
    match x
    | (MatchAny(_out, "veq:0"), let s: String) =>
      _out.print("veq:body:" + s)
    else
      _out.print("veq:else")
    end

  fun _unconv[A: Any val](x: A) =>
    match x
    | let p: ((U64, Bool) | (None, Bool)) =>
      _out.print("uc:body")
    else
      _out.print("uc:else")
    end

  fun _unconv_tuple[A: Any val](x: (U32, A)) =>
    match x
    | (Helpers.u32(_out, "uct:0", 1), let p: ((U64, Bool) | (None, Bool))) =>
      _out.print("uct:body")
    else
      _out.print("uct:else")
    end

  fun _unconv_value_tuple[A: Any val](x: (U32, A)) =>
    match x
    | (Helpers.u32(_out, "ucv:0", 1), Helpers.unconv_probe(_out, "ucv:1")) =>
      _out.print("ucv:body")
    else
      _out.print("ucv:else")
    end

  fun _any_val(x: Any val) =>
    match x
    | (Helpers.u32(_out, "av:0", 1), let s: String) =>
      _out.print("av:body:" + s)
    else
      _out.print("av:else")
    end

  fun _any_box(x: Any box) =>
    match x
    | (Helpers.tag_a(_out, "ab:0"), let f: Foo box) =>
      _out.print("ab:body:" + f.v.string())
    else
      _out.print("ab:else")
    end

  fun _any_iso(x: Any iso) =>
    match consume x
    | (Helpers.tag_a(_out, "ai:0"), let f: Foo box) =>
      _out.print("ai:body:" + f.v.string())
    else
      _out.print("ai:else")
    end

  fun _struct_in_tuple(x: ((U32, PairStruct) | None)) =>
    match x
    | (Helpers.u32(_out, "st:0", 1), _) =>
      _out.print("st:body")
    else
      _out.print("st:else")
    end

  fun _typed_dontcare_dynamic[A: Any #read](
    label: String,
    x: ((U32, A) | None))
  =>
    match x
    | (Helpers.u32(_out, label + ":0", 1), let _: Bar box) =>
      _out.print(label + ":body")
    else
      _out.print(label + ":else")
    end

  fun _untyped_dontcare_prefix[A: Any val](x: ((U32, (U32, A)) | None)) =>
    match x
    | (_, (Helpers.u32(_out, "ud:1", 2), let s: String)) =>
      _out.print("ud:body:" + s)
    else
      _out.print("ud:else")
    end

  fun _exhaustive_generic[A: (U32 | String)](x: A) =>
    match \exhaustive\ x
    | let u: U32 =>
      _out.print("ex1:u:" + u.string())
    | let s: String =>
      _out.print("ex1:s:" + s)
    end

  fun _exhaustive_tuple_last[T: ExSrc](src: T) =>
    match \exhaustive\ src.make()
    | (let t: Tag, let u: U32) =>
      _out.print("ex2:u:" + u.string())
    | (Helpers.singleton_tag(_out, "ex2:t"), let s: String) =>
      _out.print("ex2:s:" + s)
    end

  fun _exhaustive_tuple_first[T: ExSrc](src: T) =>
    match \exhaustive\ src.make()
    | (Helpers.singleton_tag(_out, "ex3:t"), let s: String) =>
      _out.print("ex3:s:" + s)
    | (let t: Tag, let u: U32) =>
      _out.print("ex3:u:" + u.string())
    end

  fun _guard_omitted[A: Any val](x: (U32, A)) =>
    match x
    | (Helpers.u32(_out, "gd:0", 1), let s: String)
      if Helpers.flag(_out, "gd:guard", s.size() > 0)
    =>
      _out.print("gd:body:" + s)
    else
      _out.print("gd:else")
    end

  fun _nosup_any_val(x: (Any val | (U32, NoSup val))) =>
    match x
    | (let u: U32, let n: NoSup val) =>
      _out.print("ns_val:" + u.string())
    else
      _out.print("ns_val:else")
    end

  fun _nosup_any_val_exhaustive(x: (Any val | (U32, NoSup val))) =>
    match \exhaustive\ x
    | let a: Any val =>
      _out.print("ns_ex:any")
    | (let u: U32, let n: NoSup val) =>
      _out.print("ns_ex:" + u.string())
    end

  fun _nosup_any_box(x: (Any box | (Foo box, NoSup))) =>
    match x
    | (let f: Foo box, let n: NoSup) =>
      _out.print("ns_box:" + f.v.string())
    else
      _out.print("ns_box:else")
    end

  fun _nosup_any_tag(x: (Any tag | (Foo tag, NoSup))) =>
    match x
    | (MatchTag(_out, "ns_tag:0"), let n: NoSup) =>
      _out.print("ns_tag:body")
    else
      _out.print("ns_tag:else")
    end

  fun _tags_from_type_arg[A](x: A) =>
    match x
    | (let f: Foo tag, let b: Bar tag) =>
      _out.print("ta_tag:body")
    else
      _out.print("ta_tag:else")
    end

  fun _readable_from_type_arg[A: Any #read](x: A) =>
    match x
    | (let f: Foo box, let b: Bar tag) =>
      _out.print("ta_box:body")
    else
      _out.print("ta_box:else")
    end

  fun _nosup_any_ref(x: (Any ref | (Foo ref, NoSup))) =>
    match x
    | (let f: Foo ref, let n: NoSup) =>
      _out.print("ns_ref:" + f.v.string())
    else
      _out.print("ns_ref:else")
    end

  fun _nosup_any_iso(x: (Any iso | (Foo val, NoSup val))) =>
    match consume x
    | (let a: Foo val, let n: NoSup val) =>
      _out.print("ns_iso:" + a.v.string())
    else
      _out.print("ns_iso:else")
    end

  fun _nosup_any_val_prefix[A: Any val](x: (Any val | (U32, A, NoSup val))) =>
    match x
    | (Helpers.u32(_out, "nsvp:0", 1), let s: String, let n: NoSup val) =>
      _out.print("nsvp:body:" + s)
    else
      _out.print("nsvp:else")
    end

  fun _nosup_any_box_prefix[A: Any box](
    x: (Any box | (Foo box, TagA box, A, NoSup)))
  =>
    match x
    | (let f: Foo box, MatchAny(_out, "nsbp:1"), let b: TagB box,
      let n: NoSup)
    =>
      _out.print("nsbp:body:" + f.v.string())
    else
      _out.print("nsbp:else")
    end

  fun _nosup_any_ref_prefix[A: Any ref](
    x: (Any ref | (Foo ref, TagA box, A, NoSup)))
  =>
    match x
    | (let f: Foo ref, MatchAny(_out, "nsrp:1"), let b: TagB ref,
      let n: NoSup)
    =>
      _out.print("nsrp:body:" + f.v.string())
    else
      _out.print("nsrp:else")
    end

  fun _nosup_any_iso_prefix[A: Any val](
    x: (Any iso | (Foo val, U32, A, NoSup val)))
  =>
    match consume x
    | (let a: Foo val, Helpers.u32(_out, "nsip:1", 3), let s: String,
      let n: NoSup val)
    =>
      _out.print("nsip:body:" + a.v.string() + ":" + s)
    else
      _out.print("nsip:else")
    end

  fun _nosup_any_nested_prefix[A: Any val](
    x: (U32, (Any val | (U32, A, NoSup val))))
  =>
    match x
    | (Helpers.u32(_out, "nsnp:0", 1),
      (Helpers.u32(_out, "nsnp:1", 2), let s: String, let n: NoSup val))
    =>
      _out.print("nsnp:body:" + s)
    else
      _out.print("nsnp:else")
    end

  fun _nosup_any_tag_prefix[A: Any val](
    x: ((U32, Any tag) | (String, (U32, A, NoSup iso))))
  =>
    match consume x
    | (let tag_str: String,
      (Helpers.u32(_out, "nstp:1", 1), let s: String, let n: NoSup iso))
    =>
      let _ = consume n
      _out.print("nstp:body:" + tag_str + ":" + s)
    else
      _out.print("nstp:else")
    end
