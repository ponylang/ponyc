class Foo
  var n: U64

  new create(n': U64) =>
    n = n'

class Bar
  var m: U64

  new create(m': U64) =>
    m = m'

struct PairStruct
  var s: U64

  new create(s': U64) =>
    s = s'

class \nosupertype\ NoSup
  let v: U64

  new val create(v': U64) =>
    v = v'

primitive CastAliasedTP[T: Any #any]
  fun apply(x: (T! | NoSup val)): T! ? =>
    x as T!

primitive MatchAnyTuple
  fun eq(that: Any val): Bool =>
    match that
    | (let u: U8, let b: Bool) => (u == 7) and b
    else
      false
    end

actor Main
  let _out: OutStream

  new create(env: Env) =>
    _out = env.out
    _direct_exhaustive((U8(7), true))
    _direct_value_pattern((U8(7), true))
    _direct_value_pattern((U8(8), true))
    _nested_element(((U8(3), false), "ok"))
    _union_with_nosup((U8(5), true))
    _union_with_nosup(NoSup(9))
    _cast_union_with_nosup((U8(6), false))
    _cast_union_with_nosup(NoSup(10))
    _nosup_ref_tuple_in_union((Foo(1), NoSup(2)))
    _nosup_ref_tuple_in_union(F32(2.5))
    _struct_ref_tuple_in_union((Foo(1), PairStruct(2)))
    _struct_ref_tuple_in_union(F32(3.5))
    _cast_aliased_any_iso((Foo(4), true))
    _cast_aliased_tp(recover iso Foo(5) end)
    _cast_any_iso_to_tuple(
      recover iso
        let pair: Any ref = (Foo(6), Bar(7))
        pair
      end)

  fun _direct_exhaustive(t: (U8, Bool)) =>
    let a: Any val =
      match \exhaustive\ t
      | let x: Any val => x
      end
    match a
    | (let u: U8, let b: Bool) =>
      _out.print("direct:" + u.string() + ":" + b.string())
    else
      _out.print("direct:else")
    end

  fun _direct_value_pattern(t: (U8, Bool)) =>
    match t
    | MatchAnyTuple => _out.print("valpat:matched")
    else
      _out.print("valpat:else")
    end

  fun _nested_element(t: ((U8, Bool), String)) =>
    match \exhaustive\ t
    | (let a: Any val, let s: String) =>
      match a
      | (let u: U8, let b: Bool) =>
        _out.print("nested:" + u.string() + ":" + b.string() + ":" + s)
      else
        _out.print("nested:inner-else")
      end
    end

  fun _union_with_nosup(x: ((U8, Bool) | NoSup val)) =>
    match x
    | let a: Any val =>
      match a
      | (let u: U8, let b: Bool) =>
        _out.print("union:" + u.string() + ":" + b.string())
      else
        _out.print("union:inner-else")
      end
    | let n: NoSup val =>
      _out.print("union:nosup:" + n.v.string())
    end

  fun _cast_union_with_nosup(x: ((U8, Bool) | NoSup val)) =>
    try
      let a: Any val = x as Any val
      match a
      | (let u: U8, let b: Bool) =>
        _out.print("cast:" + u.string() + ":" + b.string())
      else
        _out.print("cast:inner-else")
      end
    else
      _out.print("cast:error")
    end

  fun _nosup_ref_tuple_in_union(x: ((Foo ref, NoSup val) | F32)) =>
    match x
    | let a: Any val =>
      match a
      | let f: F32 => _out.print("nosupref:f32:" + f.string())
      else
        _out.print("nosupref:other")
      end
    else
      _out.print("nosupref:else")
    end

  fun _struct_ref_tuple_in_union(x: ((Foo ref, PairStruct ref) | F32)) =>
    match x
    | let a: Any val =>
      match a
      | let f: F32 => _out.print("structref:f32:" + f.string())
      else
        _out.print("structref:other")
      end
    else
      _out.print("structref:else")
    end

  fun _cast_aliased_any_iso(x: ((Foo ref, Bool) | NoSup val)) =>
    try
      let a: Any tag = x as Any iso!
      _out.print("as_aliased_iso:ok")
    else
      _out.print("as_aliased_iso:error")
    end

  fun _cast_aliased_tp(f: Foo iso) =>
    let u: (Foo iso! | NoSup val) = f
    try
      let t: Foo tag = CastAliasedTP[Foo iso](u)?
      _out.print("as_aliased_tp:ok")
    else
      _out.print("as_aliased_tp:error")
    end

  fun _cast_any_iso_to_tuple(x: Any iso) =>
    try
      (let f: Foo iso, let b: Bar tag) =
        (consume x) as (Foo iso^, Bar tag)
      _out.print("as_iso_tuple:" + f.n.string())
    else
      _out.print("as_iso_tuple:error")
    end
