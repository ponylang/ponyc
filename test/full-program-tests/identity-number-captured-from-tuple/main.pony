use "collections"

use @pony_exitcode[None](code: I32)

primitive _Check[A: Any val]
  """
  Whether a number that a match takes out of a boxed tuple as an Any val is the
  same as an equal number `x` from anywhere else, and not the same as `y`.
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

actor Main
  new create(env: Env) =>
    let n = env.args.size()

    if not _Check[Bool](n == 1, n == 2) then return end
    if not _Check[U8](n.u8(), 2) then return end
    if not _Check[I16](-n.i16(), 1) then return end
    if not _Check[U32](n.u32(), 0x1_0001) then return end
    if not _Check[F32](n.f32(), 2) then return end
    if not _Check[U64](n.u64(), 2) then return end
    if not _Check[U128](n.u128() << 100, 1) then return end

    // A number of another type, an object and a tuple.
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

    @pony_exitcode(1)
