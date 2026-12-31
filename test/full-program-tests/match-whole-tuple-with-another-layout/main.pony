// A tuple in a union is boxed as what it is, such as a (U8, U8). A pattern can
// bind the whole tuple as a type with another layout, such as (Any val, U8).
// The box can also be the one with the wider type.
use @pony_ctx[Pointer[None]]()
use @pony_triggergc[None](ctx: Pointer[None])

type AnyAny is (Any val, Any val)
type AnyByte is (Any val, U8)
type Bytes is (U8, U8)
type AnyWide is (Any val, U128, Bool)
type Num is (U8 | F64 | None)
type Nums is (Num, (Num | String))
type Nested is (AnyByte, (Any val, AnyAny))
type Named is (HasName, Any val)

interface val HasName
  fun name(): String

struct val S
  let a: U64 = 5

class val K
  let _id: U64
  new val create(id: U64) => _id = id
  fun name(): String => "K" + _id.string()

type WithStruct is (S val, Any val)
type Narrow is (U64, Bool)
type Combos is ((U64, Bool) | (None, Bool))
type NumOrText is ((U64, U8) | (String, U8))
type Texts is ((String, K) | (None, K))

// Its eq takes the operand in another layout.
class val TakesCombos
  new val create() => None
  fun eq(that: Combos): Bool =>
    match that
    | (let n: U64, let b: Bool) => (n == 7) and b
    | (None, let b: Bool) => b
    end

// The operand's type, or a part of it, isn't a subtype of the pattern's type.
// Its values still match by their elements.
primitive Unions
  fun show(p: Combos): String =>
    match p
    | (let n: U64, let b: Bool) => n.string() + " " + b.string()
    | (None, let b: Bool) => "None " + b.string()
    end

  fun combos(x: ((U64 | None), Bool)): Combos =>
    match \exhaustive\ x
    | let p: Combos => p
    end

  fun nested(x: (((U64 | None), Bool), U8)): String =>
    match \exhaustive\ x
    | (let p: Combos, let u: U8) => show(p) + "/" + u.string()
    end

  fun type_only(x: ((U64 | None), Bool)): String =>
    match x
    | let _: (Narrow | String) => "narrow"
    else
      "else"
    end

  fun value(x: ((U64 | None), Bool)): String =>
    match x
    | TakesCombos => "eq"
    else
      "ne"
    end

  fun cast(x: ((U64 | None), Bool)): String =>
    try
      match x as (Narrow | String)
      | (let n: U64, _) => n.string()
      | let s: String => s
      end
    else
      "else"
    end

  fun part(x: (((U8 | String), Bool) | F32)): String =>
    match \exhaustive\ x
    | let p: ((U8, Bool) | F32) =>
      match p
      | (let u: U8, _) => u.string()
      | let f: F32 => "f"
      end
    | (let s: String, let b: Bool) => s + " " + b.string()
    end

  fun narrow(x: (((U64 | None), Bool) | String)): U64 =>
    match x
    | let p: Narrow => p._1
    else
      0
    end

  fun param[A: Any val](x: (A, U8)): String =>
    match x
    | let p: NumOrText =>
      match p
      | (let n: U64, _) => n.string()
      | (let s: String, _) => s
      end
    else
      "else"
    end

  // The operand is a subtype here. (K | K) keeps both members.
  fun same_twice[B: K tag](x: ((K | K), String)): String =>
    match x
    | let z: (((K | K), String) | B) => "same"
    end

  fun param_in_pattern[A: Any val, B: Any val](x: ((A | B), U8)): Bool =>
    match x
    | let p: ((A, U8) | (B, U8)) => true
    end

class val Pair
  let _want: U8
  new val create(want: U8) => _want = want
  fun eq(that: AnyByte): Bool =>
    (Show(that._1) + that._2.string()) == ("a" + _want.string())

primitive Show
  fun apply(x: Any val): String =>
    match x
    | let u: U8 => "b" + u.string()
    | let u: U64 => "w" + u.string()
    | let u: U128 => "x" + u.string()
    | let f: F64 => "f" + f.string()
    | let b: Bool => b.string()
    | let s: String => s
    | let k: K => k.name()
    | None => "none"
    | (let a: Any val, let b: Any val) => "(" + apply(a) + " " + apply(b) + ")"
    else
      "?"
    end

primitive Match
  fun any(x: (AnyAny | None)): String =>
    match x
    | let v: AnyAny => Show(v._1) + " " + Show(v._2)
    | None => "None"
    end

  fun byte(x: (AnyByte | None)): String =>
    match x
    | let v: AnyByte => Show(v._1) + " " + v._2.string()
    | None => "None"
    end

  fun wide(x: (AnyWide | None)): String =>
    match x
    | let v: AnyWide => Show(v._1) + " " + v._2.string() + " " + v._3.string()
    | None => "None"
    end

  fun numbers(x: (Nums | None)): String =>
    match x
    | let v: Nums => Show(v._1) + " " + Show(v._2)
    | None => "None"
    end

  fun nested(x: Any val): String =>
    match x
    | let v: Nested =>
      Show(v._1._1) + " " + v._1._2.string() + " " + Show(v._2._1) + " "
        + Show(v._2._2._1) + " " + Show(v._2._2._2)
    else
      "else"
    end

  fun named(x: (Named | None)): String =>
    match x
    | let v: Named => v._1.name() + " " + Show(v._2)
    | None => "None"
    end

  fun with_struct(x: (WithStruct | None)): String =>
    match x
    | let v: WithStruct => v._1.a.string() + " " + Show(v._2)
    | None => "None"
    end

  // The whole tuple is an element of another one.
  fun in_tuple(x: ((AnyByte, Any val) | None)): String =>
    match x
    | (let v: AnyByte, let a: Any val) =>
      Show(v._1) + " " + v._2.string() + " " + Show(a)
    | None => "None"
    end

  fun in_any(x: ((Any val, U8) | None)): String =>
    match x
    | (let v: AnyByte, let b: U8) =>
      Show(v._1) + " " + v._2.string() + " " + b.string()
    else
      "else"
    end

  fun cast(x: (AnyByte | String)): String =>
    try
      let v = x as AnyByte
      Show(v._1) + " " + v._2.string()
    else
      "error"
    end

  fun value(x: (AnyByte | None)): String =>
    match x
    | Pair(1) => "a1"
    | Pair(2) => "a2"
    else
      "other"
    end

  fun from_any(x: Any val): String =>
    match x
    | let v: AnyByte => Show(v._1) + " " + v._2.string()
    else
      "else"
    end

  fun bytes(x: Any val): String =>
    match x
    | let v: Bytes => v._1.string() + " " + v._2.string()
    else
      "else"
    end

  // A has the tuple type, so there's no alias.
  fun type_parameter[A: Any val](x: (A | None)): (A | None) =>
    match x
    | let v: A => v
    else
      None
    end

  fun cast_type_parameter[A: Any val](x: Any val): (A | None) =>
    try x as A else None end

  fun dont_care(x: Any val): String =>
    match x
    | let _: Bytes => "bytes"
    | let _: AnyByte => "any byte"
    | (let _: AnyByte, let _: Any val) => "nested"
    else
      "else"
    end

actor Main
  let _out: OutStream

  new create(env: Env) =>
    _out = env.out
    let str: String val = "a"
    let any: Any val = U64(7)
    let s: S val = S
    let pair: (U8, U8) = (3, 4)

    _out.print(Match.any((U8(109), U8(110))))
    _out.print(Match.any((str, F64(1.5))))
    _out.print(Match.any((K(1), true)))
    _out.print(Match.any((any, None)))
    _out.print(Match.any(((U8(1), str), U128(3))))
    _out.print(Match.any(None))
    _out.print(Match.byte((U128(1), 2)))
    _out.print(Match.byte((any, 3)))
    _out.print(Match.byte((str, 4)))
    _out.print(Match.byte((true, 5)))
    _out.print(Match.wide((U8(1), 2, true)))
    _out.print(Match.wide((str, 3, false)))
    _out.print(Match.numbers((U8(1), F64(2.5))))
    _out.print(Match.numbers((None, "text")))
    _out.print(Match.nested(((U8(1), U8(2)), (U64(3), (str, K(4))))))
    _out.print(Match.nested(((any, U8(5)), (pair, (pair, false)))))
    _out.print(Match.named((K(2), U8(3))))
    _out.print(Match.with_struct((s, U8(6))))
    _out.print(Match.in_tuple(((U8(1), 2), U64(3))))
    _out.print(Match.in_tuple(((str, 2), str)))
    _out.print(Match.in_any((pair, 5)))
    // The boxes hold pointers to the inner tuples.
    let boxed_pair: Any val = pair
    let with_pointer: (Any val, U8) = (boxed_pair, 6)
    let boxed_inner: Any val = (U64(3), boxed_pair)
    let with_pointers: AnyAny = (boxed_pair, boxed_inner)
    _out.print(Match.in_any(with_pointer))
    _out.print(Match.nested(with_pointers))
    // The boxes have wider types than the patterns.
    let wide_pair: AnyAny = (U8(7), U8(8))
    let wide_text: AnyAny = (U8(7), str)
    _out.print(Match.bytes(wide_pair))
    _out.print(Match.bytes(wide_text))
    _out.print(Match.bytes(pair))
    match Match.type_parameter[AnyByte](pair)
    | (let a: Any val, let b: U8) => _out.print(Show(a) + " " + b.string())
    end
    match Match.cast_type_parameter[Bytes](wide_pair)
    | (let a: U8, let b: U8) => _out.print(a.string() + " " + b.string())
    end
    _out.print(Match.dont_care(wide_pair))
    _out.print(Match.dont_care((str, U8(1))))
    _out.print(Match.dont_care((with_pointer, None)))
    _out.print(Match.in_any((str, 5)))
    _out.print(Match.cast((U64(8), 9)))
    _out.print(Match.cast("text"))
    _out.print(Match.value((str, 2)))
    _out.print(Match.value((U8(1), 2)))
    _out.print(Match.from_any(pair))
    _out.print(Match.from_any((K(5), U8(6))))
    _out.print(Match.from_any((K(5), U64(6))))

    let numbers: Array[((U64 | None), Bool)] =
      [(7, true); (None, true); (8, false)]
    for x in numbers.values() do
      _out.print(Unions.show(Unions.combos(x)))
      _out.print(Unions.nested((x, 3)))
      _out.print(Unions.type_only(x))
      _out.print(Unions.value(x))
      _out.print(Unions.cast(x))
      _out.print(Unions.narrow(x).string())
    end
    _out.print(Unions.narrow("text").string())
    _out.print(Unions.part((U8(4), true)))
    _out.print(Unions.part(("text", true)))
    _out.print(Unions.part(F32(1)))
    _out.print(Unions.param[U64]((5, 1)))
    _out.print(Unions.param[(U64 | None)]((6, 1)))
    _out.print(Unions.param[(U64 | None)]((None, 1)))
    _out.print(Unions.param[Any val](("any", 1)))
    _out.print(Unions.param_in_pattern[U64, String](("s", 1)).string())
    _out.print(Unions.same_twice[K tag]((K(1), "s")))

    // The captured values stay alive when the boxes they came from don't.
    let texts: Array[Texts] iso = recover Array[Texts] end
    let combos: Array[Combos] iso = recover Array[Combos] end
    var c: U64 = 0
    while c < 500 do
      combos.push(Unions.combos((if (c % 5) == 0 then None else c end, true)))
      let text: ((String | None), K) =
        (if (c % 5) == 0 then None else c.string() end, K(c))
      match text | let t: Texts => texts.push(t) end
      c = c + 1
    end
    collect_combos(consume combos, consume texts, 10)

    let kept: Array[AnyAny] iso = recover Array[AnyAny] end
    var i: U64 = 0
    while i < 500 do
      let x: (AnyAny | None) =
        if (i % 2) == 0 then (i, K(i)) else (i.string(), U8(1)) end
      match x | let v: AnyAny => kept.push(v) end
      i = i + 1
    end
    collect(consume kept, 10)

  be collect(kept: Array[AnyAny] val, left: USize) =>
    @pony_triggergc(@pony_ctx())
    var n: USize = 0
    while n < 1000 do recover val String.>append("garbage") end; n = n + 1 end

    if left > 0 then
      collect(kept, left - 1)
    else
      var bad: USize = 0
      var i: U64 = 0
      for v in kept.values() do
        let want: String =
          if (i % 2) == 0 then
            "w" + i.string() + " K" + i.string()
          else
            i.string() + " b1"
          end
        if (Show(v._1) + " " + Show(v._2)) != want then bad = bad + 1 end
        i = i + 1
      end
      _out.print("bad " + bad.string())
    end

  be collect_combos(kept: Array[Combos] val, texts: Array[Texts] val,
    left: USize)
  =>
    @pony_triggergc(@pony_ctx())
    var n: USize = 0
    while n < 1000 do recover val String.>append("garbage") end; n = n + 1 end

    if left > 0 then
      collect_combos(kept, texts, left - 1)
    else
      var bad: USize = 0
      var i: U64 = 0
      for v in kept.values() do
        let want: String =
          (if (i % 5) == 0 then "None" else i.string() end) + " true"
        if Unions.show(v) != want then bad = bad + 1 end
        i = i + 1
      end
      _out.print("bad combos " + bad.string())

      bad = 0
      i = 0
      for t in texts.values() do
        let got = match \exhaustive\ t
          | (let s: String, let k: K) => s + k.name()
          | (None, let k: K) => "None" + k.name()
          end
        let want: String =
          (if (i % 5) == 0 then "None" else i.string() end) + "K" + i.string()
        if got != want then bad = bad + 1 end
        i = i + 1
      end
      _out.print("bad texts " + bad.string() + " of " + i.string())
    end
