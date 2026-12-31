// A ((U64 | NoSup), Bool) isn't an Any, because NoSup has no supertypes. But a
// value of that type with a U64 in it is an Any. A match binds it as a (U64,
// Bool).
//
// Such a tuple changes the code of matches in the whole program, so these cases
// aren't in a program with others.
use @pony_ctx[Pointer[None]]()
use @pony_triggergc[None](ctx: Pointer[None])

class \nosupertype\ val NoSup
  let s: String
  new val create(s': String) => s = s'

interface val Empty

type S is ((U64 | NoSup), Bool)
type AnyByte is (Any val, U8)
type AnyOrPair is (Any val | (NoSup, Bool))
type Mixed is ((Any val | S | NoSup), U8)
type Deep is ((S, (NoSup | None)), U8)
type Texts is ((String | NoSup), Any val)

class val TakesAny
  new val create() => None
  fun eq(that: Any val): Bool => Show(that) == "(7,true)"

primitive Show
  fun apply(x: Any val): String =>
    match x
    | let u: U64 => u.string()
    | let u: U8 => u.string()
    | let s: String => s
    | let b: Bool => b.string()
    | None => "None"
    | (let a: Any val, let b: Any val) => "(" + Show(a) + "," + Show(b) + ")"
    else
      "?"
    end

primitive Match
  fun any_first(x: S): String =>
    match \exhaustive\ x
    | let a: Any val => "any " + Show(a)
    | (let n: NoSup, _) => "nosup " + n.s
    end

  fun any_last(x: S): String =>
    match \exhaustive\ x
    | (let n: NoSup, _) => "nosup " + n.s
    | let a: Any val => "any " + Show(a)
    end

  fun boxed(x: (S | None)): String =>
    match \exhaustive\ x
    | None => "none"
    | let a: Empty => "empty " + Show(a)
    | (let n: NoSup, _) => "nosup " + n.s
    end

  fun in_union(x: S): String =>
    match \exhaustive\ x
    | let p: AnyOrPair =>
      match p
      | (let n: NoSup, _) => "nosup " + n.s
      | let a: Any val => "any " + Show(a)
      end
    end

  fun in_tuple_pattern(x: (S, U8)): String =>
    match x
    | (let a: Any val, let u: U8) => Show(a) + "/" + u.string()
    else
      "else"
    end

  fun in_tuple_type(x: (S, U8)): String =>
    match x
    | let p: AnyByte => "bytes " + Show(p)
    else
      "else"
    end

  fun cast(x: S): String =>
    try "cast " + Show(x as Any val) else "else" end

  fun value(x: S): String =>
    match x
    | TakesAny => "eq"
    else
      "ne"
    end

  fun generic[A: #read](x: A): String =>
    match x
    | let a: Any box => "generic"
    else
      "else"
    end

  // The first element can be an Any, an S or a NoSup.
  fun mixed(x: Mixed): String =>
    match x
    | let a: Any val => "mixed " + Show(a)
    else
      "else"
    end

  fun deep(x: Deep): String =>
    match \exhaustive\ x
    | let a: Any val => "deep " + Show(a)
    | ((_, let n: NoSup), _) => "second " + n.s
    | (((let n: NoSup, _), None), _) => "first " + n.s
    end

  fun in_union_type(x: (S, U8)): String =>
    match x
    | let p: (AnyByte | String) => "union"
    else
      "else"
    end

  fun intersection(x: S): String =>
    match \exhaustive\ x
    | let a: (Any val & Empty) => "both"
    | (let n: NoSup, _) => "nosup " + n.s
    end

  // The captured value is stored as an Any, so its own type has to be one.
  fun stored(x: S): String =>
    match x
    | let a: Any val => stored_again(a)
    else
      "else"
    end

  fun stored_from_tuple(x: ((S | String), U8)): String =>
    match x
    | let p: AnyByte => stored_again(p._1)
    else
      "else"
    end

  fun stored_again(a: Any val): String =>
    let x: (Any val, (U8 | NoSup)) = (a, 1)
    match x
    | let b: Any val => "stored"
    else
      "lost"
    end

  // An operand that isn't a tuple, or whose tuples are all an Any, isn't copied
  // to a new box.
  fun \noalloc\ no_tuple(x: (TakesAny | NoSup)): Bool =>
    match x
    | let a: Any val => true
    else
      false
    end

  fun \noalloc\ any_tuple(x: ((U64, Bool) | NoSup | None)): (Any val | None) =>
    match x
    | let a: Any val => a
    end

  // These operands are boxed, so the elements are tested in the box.
  fun boxed_capture(x: ((S, U8) | None)): String =>
    match x
    | (let a: Any val, let u: U8) => Show(a) + "/" + u.string()
    else
      "else"
    end

  fun boxed_value(x: ((S, U8) | None)): String =>
    match x
    | (TakesAny, _) => "eq"
    else
      "ne"
    end

  fun sizes(x: ((S | (S, Bool, (String | NoSup))), U8)): String =>
    match x
    | let a: Any val => "any"
    else
      "else"
    end

  fun more_types(x: ((U64 | String | NoSup), Bool)): String =>
    match x
    | let a: Any val => Show(a)
    else
      "else"
    end

// The type parameter's constraint has a \nosupertype\ class.
class Ref
class \nosupertype\ NoSupRef

primitive OfParam[A: ((NoSupRef ref | Ref ref) & #any)]
  fun apply(x: (A, U8)): String =>
    match x
    | let y: Any tag => "matched"
    else
      "no match"
    end

actor Main
  let _out: OutStream
  embed _kept: Array[Any val] = Array[Any val]
  embed _texts: Array[Any val] = Array[Any val]

  new create(env: Env) =>
    _out = env.out
    let number: S = (7, true)
    let nosup: S = (NoSup("n"), false)

    for x in [number; nosup].values() do
      _out.print(Match.any_first(x))
      _out.print(Match.any_last(x))
      _out.print(Match.boxed(x))
      _out.print(Match.in_union(x))
      _out.print(Match.in_tuple_pattern((x, 1)))
      _out.print(Match.in_tuple_type((x, 1)))
      _out.print(Match.cast(x))
      _out.print(Match.value(x))
      _out.print(Match.generic[S](x))
      _out.print(Match.mixed((x, 2)))
      _out.print(Match.deep(((x, None), 3)))
      _out.print(Match.in_union_type((x, 1)))
      _out.print(Match.intersection(x))
      _out.print(Match.stored(x))
      _out.print(Match.stored_from_tuple((x, 1)))
      _out.print(Match.boxed_capture((x, 1)))
      _out.print(Match.boxed_value((x, 1)))
      _out.print(Match.sizes((x, 1)))
      _out.print(Match.sizes(((x, true, "x"), 1)))
    end

    _out.print(Match.boxed(None))
    _out.print(Match.value((8, true)))
    _out.print(Match.mixed((U64(9), 2)))
    _out.print(Match.mixed((NoSup("m"), 2)))
    _out.print(Match.deep(((number, NoSup("d")), 3)))

    _out.print(Match.no_tuple(TakesAny).string())
    _out.print((Match.any_tuple((1, true)) is None).string())
    _out.print(Match.more_types((1, true)))
    _out.print(Match.more_types(("x", true)))
    _out.print(Match.more_types((NoSup("n"), true)))
    _out.print(OfParam[Ref ref]((Ref, 1)))
    _out.print(OfParam[NoSupRef ref]((NoSupRef, 1)))

    // The captured tuples stay valid after a collection.
    var i: U64 = 0
    while i < 200 do
      let x: S = (i, (i % 3) == 0)
      match x | let a: Any val => _kept.push(a) end
      let y: Texts = (i.string(), (i + 1).string())
      match y | let a: Any val => _texts.push(a) end
      i = i + 1
    end
    collect(5)

  be collect(left: USize) =>
    @pony_triggergc(@pony_ctx())
    var n: USize = 0
    while n < 1000 do recover val String.>append("garbage") end; n = n + 1 end

    if left > 0 then
      collect(left - 1)
    else
      var bad: USize = 0
      var i: U64 = 0
      for a in _kept.values() do
        let want: String =
          "(" + i.string() + "," + ((i % 3) == 0).string() + ")"
        if Show(a) != want then bad = bad + 1 end
        i = i + 1
      end
      _out.print("bad " + bad.string())

      bad = 0
      i = 0
      for a in _texts.values() do
        match a
        | (let x: String, let y: String) =>
          if (x != i.string()) or (y != (i + 1).string()) then bad = bad + 1 end
        else
          bad = bad + 1
        end
        i = i + 1
      end
      _out.print("bad texts " + bad.string() + " of " + i.string())
    end
