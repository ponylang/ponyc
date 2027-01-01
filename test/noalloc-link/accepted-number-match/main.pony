// Each \noalloc\ method passes an object to a method that reads the value if it
// gets a number instead.

class Box
  let n: U64

  new create(n': U64) =>
    n = n'

class Outer
  let pad: U64 = 1
  embed inner: Box

  new create(n: U64) =>
    inner = Box(n)

primitive Calls
  fun \noalloc\ whole(): U64 => pick(Box(3), Box(20))

  fun \noalloc\ embedded(): U64 => pick(Outer(4).inner, Box(20))

  fun pick(k: (U32 | Box box), arg: Box box): U64 =>
    match \exhaustive\ k
    | let u: U32 => u.u64()
    | let b: Box box => b.n + arg.n
    end

  fun \noalloc\ either(c: Bool): U64 =>
    pick(if c then Box(3) else Box(4) end, Box(20))

  // LLVM turns this match into a select.
  fun \noalloc\ selected(): U64 => pick_constant(Outer(5).inner)

  fun pick_constant(k: (U32 | Box box)): U64 =>
    match \exhaustive\ k
    | let u: U32 => u.u64()
    | let b: Box box => 7
    end

  fun \noalloc\ in_tuple(): U64 => pick_tuple((Outer(6).inner, 4))

  fun pick_tuple(k: ((U32 | Box box), U64)): U64 =>
    match \exhaustive\ k
    | (let u: U32, let y: U64) => u.u64() + y
    | (let b: Box box, let y: U64) => b.n + y
    end

  // LLVM doesn't inline a method that calls itself twice.
  fun \noalloc\ recursive(): U64 => add_up(Outer(3).inner, 5)

  fun add_up(k: (U32 | Box box), depth: U64): U64 =>
    let n =
      match \exhaustive\ k
      | let u: U32 => u.u64()
      | let b: Box box => b.n
      end

    if depth == 0 then
      n
    else
      (add_up(k, depth - 1) * 3) + add_up(k, depth / 2) + n
    end

  fun \noalloc\ compared(): U64 => pick_compared(Outer(3).inner)

  fun pick_compared(k: (U32 | Box box)): U64 =>
    match \exhaustive\ k
    | let u: U32 if u > 5 => 1
    | let u: U32 => 3
    | let b: Box box => 2
    end

  fun \noalloc\ flag(): U64 => pick_flag(Outer(3).inner)

  fun pick_flag(k: (Bool | Box box)): U64 =>
    match \exhaustive\ k
    | let u: Bool => if u then 1 else 2 end
    | let b: Box box => 7
    end

  fun \noalloc\ float(): U64 => pick_float(Outer(3).inner)

  fun pick_float(k: (F32 | Box box)): U64 =>
    match \exhaustive\ k
    | let u: F32 => u.u64()
    | let b: Box box => 7
    end

  // LLVM freezes the pointer in this method.
  fun \noalloc\ identity(): U64 => pick_identity(Outer(3).inner)

  fun \noinline\ pick_identity(k: (U32 | Box box)): U64 =>
    if k is U32(9) then 1 else 2 end

actor Main
  new create(env: Env) =>
    env.out.print("whole " + Calls.whole().string())
    env.out.print("embedded " + Calls.embedded().string())
    env.out.print("either " + Calls.either(env.args.size() > 5).string() + " " +
      Calls.either(env.args.size() < 5).string())
    env.out.print("selected " + Calls.selected().string())
    env.out.print("in_tuple " + Calls.in_tuple().string())
    env.out.print("recursive " + Calls.recursive().string())

    env.out.print("compared " + Calls.compared().string())
    env.out.print("flag " + Calls.flag().string())
    env.out.print("float " + Calls.float().string())
    env.out.print("identity " + Calls.identity().string())

    let number = U32(env.args.size().u32() + 8)
    env.out.print("numbers " + Calls.pick(number, Box(1)).string() + " " +
      Calls.pick_constant(number).string() + " " +
      Calls.pick_tuple((number, 1)).string() + " " +
      Calls.add_up(number, 1).string() + " " +
      Calls.pick_compared(number).string() + " " +
      Calls.pick_flag(number == 9).string() + " " +
      Calls.pick_float(number.f32()).string() + " " +
      Calls.pick_identity(number).string())
