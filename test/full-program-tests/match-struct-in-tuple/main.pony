// Each struct type has a descriptor. A struct doesn't point to it, but a boxed
// tuple with the struct in it does.
use @pony_ctx[Pointer[None]]()
use @pony_triggergc[None](ctx: Pointer[None])

struct S1
  let a: U8 = 1

struct S2
  let b: U8 = 2

struct Box[A: Any val]
  let v: A
  new create(v': A) => v = v'

struct Tagged[A]
  let id: USize
  new val create(id': USize) => id = id'

struct Keyed[A: Any val]
  let v: A
  let id: U64
  new val create(v': A, id': U64) => v = v'; id = id'
  fun eq(that: Keyed[A] box): Bool => id == that.id

class X

class val K
  new val create() => None

type Boxed is
  ( (Box[U64] val, U8)
  | (Box[String] val, U8)
  | (K, Box[U8] val)
  | (U8, (Box[String] val, Box[U64] val))
  | String )

// The strings all have the same size, so that a new one reuses the memory of one
// that was collected.
primitive Text
  fun apply(n: U64): String =>
    let digits: String val = n.string()
    recover
      let s = String(40)
      s.append(digits)
      while s.size() < 40 do s.push('.') end
      s
    end

primitive Match
  fun boxed(x: Boxed): String =>
    match \exhaustive\ x
    | (let s: Box[String] val, _) => "string " + s.v
    | (let s: Box[U64] val, let n: U8) => "u64 " + s.v.string() + n.string()
    | (let k: K, let s: Box[U8] val) => "u8 " + s.v.string()
    | (_, (let s: Box[String] val, let n: Box[U64] val)) =>
      "nested " + s.v + n.v.string()
    | let s: String => s
    end

  fun cast(x: Boxed): String =>
    try
      (let b: Box[U64] val, let n: U8) = x as (Box[U64] val, U8)
      b.v.string()
    else
      "error"
    end

  // The type argument decides these when the program compiles.
  fun alone[A: Any val](b: Box[A] val): String =>
    match b
    | let u: Box[U8] val => "u8 " + u.v.string()
    | let s: Box[String] val => "string " + s.v
    else
      "other"
    end

  fun tuple[A: Any val](b: (Box[A] val, Any val)): String =>
    match b
    | (let u: Box[U8] val, let n: U8) => "u8 " + u.v.string() + n.string()
    | (let u: Box[U8] val, _) => "u8 " + u.v.string()
    else
      "other"
    end

  fun mixed[A: Any val](b: ((Box[A] val, U8) | String)): String =>
    match b
    | (let u: Box[U8] val, let n: U8) => "u8 " + u.v.string() + n.string()
    | let s: String => s
    else
      "other"
    end

  fun pointer[A](p: Pointer[A] tag): String =>
    match p
    | let _: Pointer[U8] tag => "u8"
    | let _: Pointer[String] tag => "string"
    else
      "other"
    end

  // With X iso for A, Tagged[A!] is the same type as Tagged[X tag], which has
  // another descriptor.
  fun same_type[A](x: ((Tagged[A!] val, USize) | (Tagged[A!] val, String)))
    : String
  =>
    match \exhaustive\ x
    | (let s: Tagged[A!] val, let n: USize) =>
      "number " + s.id.string() + n.string()
    | (let s: Tagged[A!] val, let t: String) => "text " + t
    end

  fun value[A: Any val](x: Keyed[A] val): String =>
    match x
    | Keyed[U8](1, 5) => "u8 5"
    | Keyed[String]("", 6) => "string 6"
    else
      "other"
    end

  fun value_in_tuple[A: Any val](x: ((Keyed[A] val, U8) | (S1 val, U8)))
    : String
  =>
    match x
    | (Keyed[U8](1, 5), _) => "u8 5"
    | (Keyed[String]("", 6), 1) => "string 6"
    | (let s: S1 val, _) => "s1"
    else
      "other"
    end

  // Only the tuple in the union has a struct in it.
  fun beside_any(x: (Any val | (S1 val, K))): String =>
    match x
    | (let s: S1 val, let k: K) => "s1 " + s.a.string()
    else
      "other"
    end

struct Mutable
  var text: String
  new create(text': String) => text = text'

struct Other
  var text: String
  new create(text': String) => text = text'

type Held is ((Mutable ref, U64) | (Other ref, U64) | None)

// The structs aren't val, so the garbage collector has to find out which struct
// is in a tuple.
actor Holder
  let _out: OutStream
  let _held: Array[Held] = Array[Held]

  new create(out: OutStream) =>
    _out = out
    var i: U64 = 0
    while i < 500 do
      _held.push(
        if (i % 2) == 0 then (Mutable(Text(i)), i) else (Other(Text(i)), i) end)
      i = i + 1
    end
    collect(20)

  be collect(left: USize) =>
    @pony_triggergc(@pony_ctx())
    var n: USize = 0
    while n < 1000 do Text(U64.max_value()); n = n + 1 end

    if left > 0 then
      collect(left - 1)
    else
      var bad: USize = 0
      for h in _held.values() do
        match h
        | (let m: Mutable, let i: U64) =>
          if m.text != Text(i) then bad = bad + 1 end
        | (let o: Other, let i: U64) =>
          if o.text != Text(i) then bad = bad + 1 end
        end
      end
      _out.print("bad mutable " + bad.string())
    end

actor Main
  let _out: OutStream

  new create(env: Env) =>
    _out = env.out
    let s1: S1 val = recover S1 end
    let s2: S2 val = recover S2 end
    let x: ((S1 val, U8) | (S2 val, U8)) =
      if env.args.size() > 0 then (s2, 3) else (s1, 1) end
    match \exhaustive\ x
    | (let s: S1 val, _) => env.out.print("s1 " + s.a.string())
    | (let s: S2 val, _) => env.out.print("s2 " + s.b.string())
    end

    let u64: Box[U64] val = recover Box[U64](4) end
    let u8: Box[U8] val = recover Box[U8](5) end
    let str: Box[String] val = recover Box[String]("five") end

    let all = [as Boxed: (u64, 1); (str, 1); (K, u8); (1, (str, u64)); "s"]

    for b in all.values()
    do
      env.out.print(Match.boxed(b))
      env.out.print("  " + Match.cast(b))
    end

    env.out.print(Match.alone[U8](u8))
    env.out.print(Match.alone[String](str))
    env.out.print(Match.alone[U64](u64))
    env.out.print(Match.tuple[U8]((u8, U8(2))))
    env.out.print(Match.tuple[U8]((u8, "x")))
    env.out.print(Match.tuple[U64]((u64, U8(2))))
    env.out.print(Match.mixed[U8]((u8, 3)))
    env.out.print(Match.mixed[U64]((u64, 3)))
    env.out.print(Match.mixed[U64]("text"))
    env.out.print(Match.pointer[U8]("x".cpointer()))
    env.out.print(Match.pointer[U16](Pointer[U16]))
    env.out.print(Match.same_type[X iso]((Tagged[X tag](7), USize(3))))
    env.out.print(Match.same_type[X trn]((Tagged[X box](8), "x")))
    env.out.print(Match.value[U8](Keyed[U8](0, 5)))
    env.out.print(Match.value[U8](Keyed[U8](0, 6)))
    env.out.print(Match.value[String](Keyed[String]("x", 6)))
    env.out.print(Match.value[U64](Keyed[U64](1, 5)))
    env.out.print(Match.value_in_tuple[U8]((Keyed[U8](0, 5), 1)))
    env.out.print(Match.value_in_tuple[String]((Keyed[String]("x", 6), 1)))
    env.out.print(Match.value_in_tuple[U64]((Keyed[U64](1, 5), 1)))
    env.out.print(Match.value_in_tuple[U8]((s1, 1)))
    env.out.print(Match.beside_any((s1, K)))
    env.out.print(Match.beside_any((s2.b, K)))
    env.out.print(Match.beside_any("x"))

    // Keep tuples with structs across garbage collections.
    let kept: Array[Boxed] iso = recover Array[Boxed] end
    var i: U64 = 0
    while i < 500 do
      let v: String val = Text(i)
      kept.push(if (i % 2) == 0 then
        (recover val Box[U64](i) end, 1)
      else
        (recover val Box[String](v) end, 1)
      end)
      i = i + 1
    end
    collect(consume kept, 20)

  be collect(kept: Array[Boxed] val, left: USize) =>
    @pony_triggergc(@pony_ctx())
    var n: USize = 0
    while n < 1000 do Text(U64.max_value()); n = n + 1 end

    if left > 0 then
      collect(kept, left - 1)
    else
      var bad: USize = 0
      var i: U64 = 0
      for b in kept.values() do
        let expected: String =
          if (i % 2) == 0 then
            "u64 " + i.string() + "1"
          else
            "string " + Text(i)
          end
        if Match.boxed(b) != expected then bad = bad + 1 end
        i = i + 1
      end
      _out.print("bad " + bad.string())
      Holder(_out)
    end
