use @pony_exitcode[None](code: I32)

class val C

primitive P

primitive _Check
  """
  Whether `is` gives `same` for each form of the tuple (x, 1) compared with each
  form of (y, 1), and whether forms that are the same have the same digest. A
  form is boxed or not, and its first element has its own type or an abstract
  one. The parameters ex and ey are x and y with an abstract type.
  """
  fun apply[A: Any val, B: Any val, E: Any val, F: Any val](
    x: A,
    y: B,
    ex: E,
    ey: F,
    same: Bool)
    : Bool
  =>
    let c: (A, U8) = (x, 1)
    let d: (B, U8) = (y, 1)
    let ec: (E, U8) = (ex, 1)
    let ed: (F, U8) = (ey, 1)
    let bc: Any val = c
    let bd: Any val = d
    let bec: Any val = ec
    let bed: Any val = ed
    let digest = digestof c

    ((c is d) == same) and ((c is ed) == same) and ((c is bd) == same) and
      ((c is bed) == same) and
      ((ec is d) == same) and ((ec is ed) == same) and
      ((ec is bd) == same) and ((ec is bed) == same) and
      ((bc is d) == same) and ((bc is ed) == same) and
      ((bc is bd) == same) and ((bc is bed) == same) and
      ((bec is d) == same) and ((bec is ed) == same) and
      ((bec is bd) == same) and ((bec is bed) == same) and
      ((bd is bec) == same) and ((bed is bc) == same) and
      ((ed is bc) == same) and ((d is bec) == same) and
      (not same or
        ((digest == digestof d) and (digest == digestof ec) and
          (digest == digestof ed) and (digest == digestof bc) and
          (digest == digestof bd) and (digest == digestof bec) and
          (digest == digestof bed)))

actor Main
  new create(env: Env) =>
    let n = env.args.size()
    let u8 = n.u8()
    let u64 = n.u64()
    let c1: C = C
    let c2: C = C

    // Numbers of each size, equal and different, and of different types.
    if not _Check[Bool, Bool, Any val, Any val](
      n == 1, n == 1, n == 1, n == 1, true)
    then
      @pony_exitcode(2)
      return
    end
    if not _Check[Bool, Bool, Any val, Any val](
      n == 1, n == 2, n == 1, n == 2, false)
    then
      @pony_exitcode(3)
      return
    end
    if not _Check[U8, U8, Any val, Any val](
      u8, u8, u8, u8, true)
    then
      @pony_exitcode(4)
      return
    end
    if not _Check[U8, U8, Any val, Any val](
      u8, u8 + 1, u8, u8 + 1, false)
    then
      @pony_exitcode(5)
      return
    end
    if not _Check[I16, I16, Any val, Any val](
      I16(-5), -(n.i16() + 4), I16(-5), -(n.i16() + 4), true)
    then
      @pony_exitcode(6)
      return
    end
    if not _Check[I16, I16, Any val, Any val](
      I16(-5), I16(5), I16(-5), I16(5), false)
    then
      @pony_exitcode(7)
      return
    end
    if not _Check[U32, U32, Any val, Any val](
      n.u32(), U32(1), n.u32(), U32(1), true)
    then
      @pony_exitcode(8)
      return
    end
    if not _Check[U32, U32, Any val, Any val](
      n.u32() + 0x1_0000, U32(1), n.u32() + 0x1_0000, U32(1), false)
    then
      @pony_exitcode(9)
      return
    end
    if not _Check[F32, F32, Any val, Any val](
      n.f32(), F32(1), n.f32(), F32(1), true)
    then
      @pony_exitcode(10)
      return
    end
    if not _Check[U64, U64, Any val, Any val](
      u64, U64(1), u64, U64(1), true)
    then
      @pony_exitcode(11)
      return
    end
    if not _Check[U64, U64, Any val, Any val](
      u64, U64(2), u64, U64(2), false)
    then
      @pony_exitcode(12)
      return
    end
    if not _Check[U128, U128, Any val, Any val](
      n.u128() << 100, U128(1) << 100, n.u128() << 100, U128(1) << 100, true)
    then
      @pony_exitcode(13)
      return
    end
    if not _Check[U128, U128, Any val, Any val](
      n.u128() << 100, U128(1), n.u128() << 100, U128(1), false)
    then
      @pony_exitcode(14)
      return
    end
    if not _Check[U8, I8, Any val, Any val](
      u8, n.i8(), u8, n.i8(), false)
    then
      @pony_exitcode(15)
      return
    end
    if not _Check[U8, U64, Any val, Any val](
      u8, u64, u8, u64, false)
    then
      @pony_exitcode(16)
      return
    end
    if not _Check[U64, I64, Any val, Any val](
      u64, n.i64(), u64, n.i64(), false)
    then
      @pony_exitcode(17)
      return
    end

    // Objects.
    if not _Check[C, C, Any val, Any val](
      c1, c1, c1, c1, true)
    then
      @pony_exitcode(18)
      return
    end
    if not _Check[C, C, Any val, Any val](
      c1, c2, c1, c2, false)
    then
      @pony_exitcode(19)
      return
    end
    if not _Check[P, P, Any val, Any val](
      P, P, P, P, true)
    then
      @pony_exitcode(20)
      return
    end
    if not _Check[P, None, Any val, Any val](
      P, None, P, None, false)
    then
      @pony_exitcode(21)
      return
    end
    if not _Check[C, U64, Any val, Any val](
      c1, u64, c1, u64, false)
    then
      @pony_exitcode(22)
      return
    end
    if not _Check[U8, C, Any val, Any val](
      u8, c1, u8, c1, false)
    then
      @pony_exitcode(23)
      return
    end

    // Tuples.
    if not _Check[(U64, U8), (U64, U8), Any val, Any val](
      (u64, U8(2)), (U64(1), U8(2)), (u64, U8(2)), (U64(1), U8(2)), true)
    then
      @pony_exitcode(24)
      return
    end
    if not _Check[(U64, U8), (U64, U8), Any val, Any val](
      (u64, U8(2)), (U64(1), U8(3)), (u64, U8(2)), (U64(1), U8(3)), false)
    then
      @pony_exitcode(25)
      return
    end
    if not _Check[(Any val, U8), (U64, U8), Any val, Any val](
      (u64, U8(2)), (U64(1), U8(2)), (u64, U8(2)), (U64(1), U8(2)), true)
    then
      @pony_exitcode(26)
      return
    end
    if not _Check[(Any val, U8), (U64, Any val), Any val, Any val](
      (u8, U8(2)), (U64(1), U8(2)), (u8, U8(2)), (U64(1), U8(2)), false)
    then
      @pony_exitcode(27)
      return
    end
    if not _Check[(U64, U8), (U64, U8, U8), Any val, Any val](
      (u64, U8(2)),
      (U64(1), U8(2), U8(3)),
      (u64, U8(2)),
      (U64(1), U8(2), U8(3)),
      false)
    then
      @pony_exitcode(28)
      return
    end
    if not _Check[(U64, U8), U64, Any val, Any val](
      (u64, U8(2)), u64, (u64, U8(2)), u64, false)
    then
      @pony_exitcode(29)
      return
    end
    if not _Check[U8, (U64, U8), Any val, Any val](
      u8, (u64, U8(2)), u8, (u64, U8(2)), false)
    then
      @pony_exitcode(30)
      return
    end
    if not _Check[(U64, U8), C, Any val, Any val](
      (u64, U8(2)), c1, (u64, U8(2)), c1, false)
    then
      @pony_exitcode(31)
      return
    end
    if not _Check[((U8, C), U8), ((U8, C), U8), Any val, Any val](
      ((u8, c1), U8(2)),
      ((U8(1), c1), U8(2)),
      ((u8, c1), U8(2)),
      ((U8(1), c1), U8(2)),
      true)
    then
      @pony_exitcode(32)
      return
    end
    if not _Check[((U8, C), U8), ((U8, C), U8), Any val, Any val](
      ((u8, c1), U8(2)),
      ((U8(1), c2), U8(2)),
      ((u8, c1), U8(2)),
      ((U8(1), c2), U8(2)),
      false)
    then
      @pony_exitcode(33)
      return
    end

    // Abstract types that can hold fewer kinds of values than Any.
    if not _Check[U64, U64, (U64 | None), (U64 | None)](
      u64, U64(1), u64, U64(1), true)
    then
      @pony_exitcode(34)
      return
    end
    if not _Check[U64, U64, (U64 | None), (U64 | None)](
      u64, U64(2), u64, U64(2), false)
    then
      @pony_exitcode(35)
      return
    end
    if not _Check[U32, U32, (U32 | None), (U32 | None)](
      n.u32(), U32(1), n.u32(), U32(1), true)
    then
      @pony_exitcode(36)
      return
    end
    if not _Check[U32, U32, (U32 | None), (U32 | None)](
      n.u32(), U32(2), n.u32(), U32(2), false)
    then
      @pony_exitcode(37)
      return
    end
    if not _Check[U32, U32, (U32 | U64), (U32 | None)](
      n.u32(), U32(1), n.u32(), U32(1), true)
    then
      @pony_exitcode(38)
      return
    end
    if not _Check[(U64, U8), (U64, U8), ((U64, U8) | None), ((U64, U8) | None)](
      (u64, U8(2)), (U64(1), U8(2)), (u64, U8(2)), (U64(1), U8(2)), true)
    then
      @pony_exitcode(39)
      return
    end
    if not _Check[(U64, U8), (U64, U8), ((U64, U8) | None), ((U64, U8) | None)](
      (u64, U8(2)), (U64(1), U8(3)), (u64, U8(2)), (U64(1), U8(3)), false)
    then
      @pony_exitcode(40)
      return
    end
    if not _Check[U64, U64, Stringable val, Stringable val](
      u64, U64(1), u64, U64(1), true)
    then
      @pony_exitcode(41)
      return
    end
    if not _Check[U8, U8, Stringable val, Stringable val](
      u8, U8(2), u8, U8(2), false)
    then
      @pony_exitcode(42)
      return
    end
    if not _Check[String, U64, (String | None), (U64 | None)](
      "a", u64, "a", u64, false)
    then
      @pony_exitcode(43)
      return
    end
    if not _Check[String, (U64, U8), (String | None), ((U64, U8) | None)](
      "a", (u64, U8(2)), "a", (u64, U8(2)), false)
    then
      @pony_exitcode(44)
      return
    end
    if not _Check[U64, (U64, U8), (U64 | None), ((U64, U8) | None)](
      u64, (u64, U8(2)), u64, (u64, U8(2)), false)
    then
      @pony_exitcode(45)
      return
    end

    // Abstract elements after the first one.
    let l: (U8, Any val, (Any val, U32)) = (1, u64, (n.u32(), 2))
    let bl: Any val = l
    let equal: Any val = (U8(1), u64, (n.u32(), U32(2)))
    let other: Any val = (U8(1), u64 + 1, (n.u32(), U32(2)))
    let other': Any val = (U8(1), u64, (n.u32() + 1, U32(2)))
    if
      (l isnt equal) or (equal isnt l) or
      (bl isnt equal) or (equal isnt bl) or
      (l is other) or (other is l) or (bl is other) or (other is bl) or
      (l is other') or (other' is l) or (bl is other') or (other' is bl)
    then
      @pony_exitcode(46)
      return
    end

    @pony_exitcode(1)
