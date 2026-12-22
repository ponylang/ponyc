use @pony_exitcode[None](code: I32)

class val C

actor Main
  new create(env: Env) =>
    let n = env.args.size().u64()
    if _share_a_tuple(n) and _share_a_number(n) and _share_both(n) then
      @pony_exitcode(1)
    end

  fun _share_a_tuple(n: U64): Bool =>
    // The two unions share only the tuple type, so the values can be of kinds
    // that only one of the unions has.
    let number: (U64 | (U8, U8)) = n
    let string: (String | (U8, U8)) = "a"
    let c: C = C
    let class_or: (C | U64 | (U8, U8)) = c
    let float: (F64 | (U8, U8)) = n.f64()
    let l: (U64 | (U8, U8)) = (n.u8(), 2)
    let r: (String | (U8, U8)) = (n.u8(), 2)
    let r': (String | (U8, U8)) = (n.u8(), 3)

    let small: (U8 | (U8, U8)) = n.u8()
    let small_tuple: (U8 | (U8, U8)) = (n.u8(), 2)

    if (number is string) or (string is number) then return false end
    if (class_or is string) or (string is class_or) then return false end
    if (number is float) or (float is number) then return false end
    if (number is r) or (r is number) then return false end
    if (l isnt r) or (r isnt l) then return false end
    if (l is r') or (r' is l) then return false end
    if (small is string) or (string is small) then return false end
    if (small is r) or (r is small) then return false end
    if (small is number) or (number is small) then return false end
    if (small_tuple isnt r) or (r isnt small_tuple) then return false end
    true

  fun _share_a_number(n: U64): Bool =>
    let number: (U64 | (U8, U8)) = n
    let tuple: (U64 | (U8, U8)) = (n.u8(), 2)
    let same: (U64 | None) = n
    let other: (U64 | None) = n + 1
    let signed: (U64 | I64) = n.i64()
    let unsigned: (U64 | I64) = n

    if (number isnt same) or (same isnt number) then return false end
    if (number is other) or (other is number) then return false end
    if (tuple is same) or (same is tuple) then return false end
    if (signed is unsigned) or (unsigned is signed) then return false end
    if (signed is same) or (same is signed) then return false end
    if (unsigned isnt same) or (same isnt unsigned) then return false end
    if (unsigned is other) or (other is unsigned) then return false end
    true

  fun _share_both(n: U64): Bool =>
    let number: (U64 | (U8, U8)) = n
    let number': (U64 | (U8, U8)) = n
    let number'': (U64 | (U8, U8)) = n + 1
    let tuple: (U64 | (U8, U8)) = (n.u8(), 2)
    let tuple': (U64 | (U8, U8)) = (n.u8(), 2)
    let tuple'': (U64 | (U8, U8)) = (n.u8(), 3)

    if (number isnt number') or (number is number'') then return false end
    if (tuple isnt tuple') or (tuple is tuple'') then return false end
    if (number is tuple) or (tuple is number) then return false end
    true
