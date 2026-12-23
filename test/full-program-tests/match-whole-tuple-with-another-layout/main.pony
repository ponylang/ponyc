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

    // The captured values stay alive when the boxes they came from don't.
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
