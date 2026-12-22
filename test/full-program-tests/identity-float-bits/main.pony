use "collections"

use @pony_exitcode[None](code: I32)

primitive _Check[A: (Real[A] val & (F32 | F64))]
  """
  Whether `is` on x and y gives `same` for each static type below, and whether
  values that are the same have the same digest.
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

actor Main
  new create(env: Env) =>
    // Reading the values at run time stops the compiler from folding them.
    let n = env.args.size().u64()
    let z64 = F64.from_bits(n - 1)
    let m64 = F64.from_bits((n - 1) + 0x8000_0000_0000_0000)
    let nan64 = F64.from_bits((n - 1) + 0x7FF8_0000_0000_0000)
    let nan64' = F64.from_bits(n + 0x7FF8_0000_0000_0000)
    let z32 = F32.from_bits((n - 1).u32())
    let m32 = F32.from_bits((n - 1).u32() + 0x8000_0000)
    let nan32 = F32.from_bits((n - 1).u32() + 0x7FC0_0000)
    let nan32' = F32.from_bits(n.u32() + 0x7FC0_0000)

    if not _Check[F64](z64, z64, true) then return end
    if not _Check[F64](z64, m64, false) then return end
    if not _Check[F64](nan64, nan64, true) then return end
    if not _Check[F64](nan64, nan64', false) then return end
    if not _Check[F32](z32, z32, true) then return end
    if not _Check[F32](z32, m32, false) then return end
    if not _Check[F32](nan32, nan32, true) then return end
    if not _Check[F32](nan32, nan32', false) then return end

    let set = SetIs[F64]
    set.set(nan64)
    set.set(nan64)
    set.set(z64)
    set.set(m64)
    if set.size() != 3 then return end

    // The searches of an array use `is` unless they're given another function.
    let array = [z64; nan64]
    if array.contains(m64) or not array.contains(nan64) then return end
    if not array.contains(m64, {(l, r) => l == r }) then return end

    @pony_exitcode(1)
