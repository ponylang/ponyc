use "collections"

primitive _SS08Check[A: (Real[A] val & (F32 | F64))]
  """
  Return true if `is` on `x` and `y` yields `same` across unboxed, union,
  `Any`, and tuple types. When `same` is true, also verify matching digests.
  """
  fun apply(x: A, y: A, same: Bool): Bool =>
    let bx: (A | None) = x
    let by: (A | None) = y
    let ax: Any val = x
    let ay: Any val = y
    let tx: (A, U8) = (x, 1)
    let ty: (A, U8) = (y, 1)
    let atx: Any val = tx
    let aty: Any val = ty
    let etx: (Any val, U8) = (x, 1)
    let ety: (Any val, U8) = (y, 1)

    ((x is y) == same) and ((x isnt y) == not same) and
      ((bx is by) == same) and ((x is by) == same) and ((bx is y) == same) and
      ((ax is ay) == same) and ((x is ay) == same) and ((ax is y) == same) and
      ((tx is ty) == same) and ((atx is aty) == same) and
      ((tx is aty) == same) and ((atx is ty) == same) and
      ((etx is ety) == same) and ((etx is aty) == same) and
      ((aty is etx) == same) and ((etx is ty) == same) and
      (not same or
        (((digestof x) == (digestof by)) and
          ((digestof x) == (digestof ay)) and
          ((digestof tx) == (digestof aty)) and
          ((digestof tx) == (digestof ety))))

primitive SS08Run
  fun apply(env: Env, out: _SyncOut) =>
    let case_label = "identity-float-bits"
    let n = env.args.size().u64()
    let z64 = F64.from_bits(n - 1)
    let m64 = F64.from_bits((n - 1) + 0x8000_0000_0000_0000)
    let nan64 = F64.from_bits((n - 1) + 0x7FF8_0000_0000_0000)
    let nan64' = F64.from_bits(n + 0x7FF8_0000_0000_0000)
    let z32 = F32.from_bits((n - 1).u32())
    let m32 = F32.from_bits((n - 1).u32() + 0x8000_0000)
    let nan32 = F32.from_bits((n - 1).u32() + 0x7FC0_0000)
    let nan32' = F32.from_bits(n.u32() + 0x7FC0_0000)

    if not _SS08Check[F64](z64, z64, true) then return end
    if not _SS08Check[F64](z64, m64, false) then return end
    if not _SS08Check[F64](nan64, nan64, true) then return end
    if not _SS08Check[F64](nan64, nan64', false) then return end
    if not _SS08Check[F32](z32, z32, true) then return end
    if not _SS08Check[F32](z32, m32, false) then return end
    if not _SS08Check[F32](nan32, nan32, true) then return end
    if not _SS08Check[F32](nan32, nan32', false) then return end

    let set = SetIs[F64]
    set.set(nan64)
    set.set(nan64)
    set.set(z64)
    set.set(m64)
    if set.size() != 3 then return end

    let array = [z64; nan64]
    if array.contains(m64) or not array.contains(nan64) then return end
    if not array.contains(m64, {(l, r) => l == r }) then return end

    out.exit(case_label, 1)

primitive _SS09Check[A: Any val]
  """
  Return true if a value extracted from a boxed tuple as `Any val` has the
  same identity and digest as `x`, and differs in identity from `y`.
  """
  fun apply(x: A, y: A): Bool =>
    let tuple: Any val = (x, y)
    let ax: Any val = x
    let ay: Any val = y

    match tuple
    | (let cx: Any val, let cy: Any val) =>
      let set = SetIs[Any val]
      set.set(cx)
      set.set(ax)
      let tx: (Any val, U8) = (cx, 1)
      let tx': (Any val, U8) = (ax, 1)

      (cx is ax) and (ax is cx) and (cx is x) and (x is cx) and (cx is cx) and
        (cx isnt cy) and (cx isnt ay) and (ay isnt cx) and
        (tx is tx') and (tx' is tx) and (set.size() == 1) and
        _in_boxed_tuples(tx, x, y) and
        ((digestof cx) == (digestof ax))
    else
      false
    end

  fun _in_boxed_tuples(tx: (Any val, U8), x: A, y: A): Bool =>
    let btx: Any val = tx
    let bx: Any val = (x, U8(1))
    let by: Any val = (y, U8(1))

    (tx is bx) and (bx is tx) and (btx is bx) and (bx is btx) and
      (tx is btx) and (btx is tx) and
      (tx isnt by) and (by isnt tx) and (btx isnt by) and (by isnt btx)

primitive SS09Run
  fun apply(env: Env, out: _SyncOut) =>
    let case_label = "identity-number-captured-from-tuple"
    let n = env.args.size()

    if not _SS09Check[Bool](n == 1, n == 2) then return end
    if not _SS09Check[U8](n.u8(), 2) then return end
    if not _SS09Check[I16](-n.i16(), 1) then return end
    if not _SS09Check[U32](n.u32(), 0x1_0001) then return end
    if not _SS09Check[F32](n.f32(), 2) then return end
    if not _SS09Check[U64](n.u64(), 2) then return end
    if not _SS09Check[U128](n.u128() << 100, 1) then return end

    let tuple: Any val = (n.u8(), U8(2))
    match tuple
    | (let c: Any val, _) =>
      let i: Any val = n.i8()
      let s: Any val = "a"
      if (c is i) or (i is c) or (c is s) or (s is c) then return end
      if (c is tuple) or (tuple is c) then return end
    else
      return
    end

    out.exit(case_label, 1)
