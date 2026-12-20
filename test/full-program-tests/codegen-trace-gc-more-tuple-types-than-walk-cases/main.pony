use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()
use @pony_exitcode[None](code: I32)

// Main keeps boxed tuples of 80 types, (E, A, B) for 80 pairs of machine word
// types A and B, in an Array[Any val], 5 boxes of each type. TupleWalkFields
// has at most GENTRACE_TUPLE_WALK_CASES distinct cases
// (src/libponyc/codegen/gentrace.h). The program has more tuple types than
// that, so TupleWalkFields walks the boxes of some of them with its loop over
// the field list. Only the Array's element trace, which walks each box, keeps
// each E and the String in its field alive across Main's garbage collections.

class val E
  let n: U64
  let text: String

  new val create(n': U64) =>
    n = n'
    text = recover val "payload-" + n'.string() end

actor Main
  let _held: Array[Any val] = Array[Any val]
  var _rounds: USize = 0

  new create(env: Env) =>
    var i: U64 = 0
    while i < 400 do
      fill(i)
      i = i + 1
    end
    churn()

  fun ref fill(i: U64) =>
    match i % 80
    | 0 => _held.push((E(i), i.u8(), i.u8()))
    | 1 => _held.push((E(i), i.u8(), i.u16()))
    | 2 => _held.push((E(i), i.u8(), i.u32()))
    | 3 => _held.push((E(i), i.u8(), i))
    | 4 => _held.push((E(i), i.u8(), i.u128()))
    | 5 => _held.push((E(i), i.u8(), i.ulong()))
    | 6 => _held.push((E(i), i.u8(), i.usize()))
    | 7 => _held.push((E(i), i.u8(), i.i8()))
    | 8 => _held.push((E(i), i.u8(), i.i16()))
    | 9 => _held.push((E(i), i.u8(), i.i32()))
    | 10 => _held.push((E(i), i.u8(), i.i64()))
    | 11 => _held.push((E(i), i.u8(), i.i128()))
    | 12 => _held.push((E(i), i.u8(), i.ilong()))
    | 13 => _held.push((E(i), i.u8(), i.isize()))
    | 14 => _held.push((E(i), i.u8(), i.f32()))
    | 15 => _held.push((E(i), i.u8(), i.f64()))
    | 16 => _held.push((E(i), i.u8(), (i % 2) == 0))
    | 17 => _held.push((E(i), i.u16(), i.u8()))
    | 18 => _held.push((E(i), i.u16(), i.u16()))
    | 19 => _held.push((E(i), i.u16(), i.u32()))
    | 20 => _held.push((E(i), i.u16(), i))
    | 21 => _held.push((E(i), i.u16(), i.u128()))
    | 22 => _held.push((E(i), i.u16(), i.ulong()))
    | 23 => _held.push((E(i), i.u16(), i.usize()))
    | 24 => _held.push((E(i), i.u16(), i.i8()))
    | 25 => _held.push((E(i), i.u16(), i.i16()))
    | 26 => _held.push((E(i), i.u16(), i.i32()))
    | 27 => _held.push((E(i), i.u16(), i.i64()))
    | 28 => _held.push((E(i), i.u16(), i.i128()))
    | 29 => _held.push((E(i), i.u16(), i.ilong()))
    | 30 => _held.push((E(i), i.u16(), i.isize()))
    | 31 => _held.push((E(i), i.u16(), i.f32()))
    | 32 => _held.push((E(i), i.u16(), i.f64()))
    | 33 => _held.push((E(i), i.u16(), (i % 2) == 0))
    | 34 => _held.push((E(i), i.u32(), i.u8()))
    | 35 => _held.push((E(i), i.u32(), i.u16()))
    | 36 => _held.push((E(i), i.u32(), i.u32()))
    | 37 => _held.push((E(i), i.u32(), i))
    | 38 => _held.push((E(i), i.u32(), i.u128()))
    | 39 => _held.push((E(i), i.u32(), i.ulong()))
    | 40 => _held.push((E(i), i.u32(), i.usize()))
    | 41 => _held.push((E(i), i.u32(), i.i8()))
    | 42 => _held.push((E(i), i.u32(), i.i16()))
    | 43 => _held.push((E(i), i.u32(), i.i32()))
    | 44 => _held.push((E(i), i.u32(), i.i64()))
    | 45 => _held.push((E(i), i.u32(), i.i128()))
    | 46 => _held.push((E(i), i.u32(), i.ilong()))
    | 47 => _held.push((E(i), i.u32(), i.isize()))
    | 48 => _held.push((E(i), i.u32(), i.f32()))
    | 49 => _held.push((E(i), i.u32(), i.f64()))
    | 50 => _held.push((E(i), i.u32(), (i % 2) == 0))
    | 51 => _held.push((E(i), i, i.u8()))
    | 52 => _held.push((E(i), i, i.u16()))
    | 53 => _held.push((E(i), i, i.u32()))
    | 54 => _held.push((E(i), i, i))
    | 55 => _held.push((E(i), i, i.u128()))
    | 56 => _held.push((E(i), i, i.ulong()))
    | 57 => _held.push((E(i), i, i.usize()))
    | 58 => _held.push((E(i), i, i.i8()))
    | 59 => _held.push((E(i), i, i.i16()))
    | 60 => _held.push((E(i), i, i.i32()))
    | 61 => _held.push((E(i), i, i.i64()))
    | 62 => _held.push((E(i), i, i.i128()))
    | 63 => _held.push((E(i), i, i.ilong()))
    | 64 => _held.push((E(i), i, i.isize()))
    | 65 => _held.push((E(i), i, i.f32()))
    | 66 => _held.push((E(i), i, i.f64()))
    | 67 => _held.push((E(i), i, (i % 2) == 0))
    | 68 => _held.push((E(i), i.u128(), i.u8()))
    | 69 => _held.push((E(i), i.u128(), i.u16()))
    | 70 => _held.push((E(i), i.u128(), i.u32()))
    | 71 => _held.push((E(i), i.u128(), i))
    | 72 => _held.push((E(i), i.u128(), i.u128()))
    | 73 => _held.push((E(i), i.u128(), i.ulong()))
    | 74 => _held.push((E(i), i.u128(), i.usize()))
    | 75 => _held.push((E(i), i.u128(), i.i8()))
    | 76 => _held.push((E(i), i.u128(), i.i16()))
    | 77 => _held.push((E(i), i.u128(), i.i32()))
    | 78 => _held.push((E(i), i.u128(), i.i64()))
    | 79 => _held.push((E(i), i.u128(), i.i128()))
    end

  be churn() =>
    let junk = Array[String]
    var i: U64 = 0
    while i < 20000 do
      junk.push(recover val "garbage-" + i.string() end)
      i = i + 1
    end
    @pony_triggergc(@pony_ctx())
    _rounds = _rounds + 1
    if _rounds < 5 then churn() else check() end

  be check() =>
    var good: USize = 0
    var i: U64 = 0
    for h in _held.values() do
      match h
      | (let e: E, _, _) =>
        if (e.n == i) and (e.text == ("payload-" + i.string())) then
          good = good + 1
        end
      end
      i = i + 1
    end
    @pony_exitcode(if good == 400 then 1 else 2 end)
