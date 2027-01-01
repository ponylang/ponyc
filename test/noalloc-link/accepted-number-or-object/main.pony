// In each \noalloc\ method, the matched value is an object or a number, and a
// case reads the number. The linker leaves out the tests that it knows the
// result of, or combines them. It still has to find out that the read never
// gets the address of the object.

use @abs[I32](n: I32)

class Box
  let n: U64

  new create(n': U64) =>
    n = n'

trait Adds
  fun add(k: U64): U64

class AddsField is Adds
  let n: U64

  new create(n': U64) =>
    n = n'

  fun add(k: U64): U64 => n + k

class AddsTwice is Adds
  let n: U64

  new create(n': U64) =>
    n = n'

  fun add(k: U64): U64 => (n * 2) + k

primitive Calls
  fun \noalloc\ inner_match(c: Bool, x: U8): U64 =>
    pick_inner(if c then Box(1) elseif x == 3 then None else x end)

  fun \noalloc\ later_trait(x: U64): U64 =>
    let arg = Box(1)
    var k: (U32 | U8 | AddsField | AddsTwice | Box) = U8(2)
    if x == 2 then k = Box(4) end
    if (x + arg.n) == 4 then k = x.u32() end
    if x == 1 then k = AddsField(5) end
    match k
    | let u: U32 => u.u64()
    | let a: Adds box => add(a, arg.n)
    else
      7
    end

  fun \noalloc\ replaced_number(x: U64): U64 =>
    var k: (Box | AddsField | U32 | U8) =
      if x == 1 then opaque(1); U32(5)
      elseif x == 2 then Box(x)
      elseif x == 3 then opaque(2); U8(7)
      else AddsField(x)
      end
    opaque(x)
    match k
    | let b: Box => return b.n
    | let a: AddsField => return a.n * 3
    | let u: U8 => opaque(77); k = U8(3)
    end
    opaque(x + 4)
    opaque(x + 5)
    match k
    | let u: U32 => u.u64()
    | let u: U8 => opaque(u.u64())
    else
      0
    end

  fun pick_inner(k: (AddsField | Box | U8 | U32 | None)): U64 =>
    match k
    | let p: (AddsField | U8) => number(p)
    else
      5
    end

  fun number(p: (AddsField | U8)): U64 =>
    match \exhaustive\ p
    | let a: AddsField => a.n
    | let u: U8 => u.u64()
    end

  fun add(a: Adds box, k: U64): U64 => a.add(k)

  fun \noinline\ opaque(x: U64): U64 => @abs(x.i32()).u64() * 3

actor Main
  new create(env: Env) =>
    let no = env.args.size() > 100
    let one = env.args.size().u64()
    env.out.print("inner_match " + Calls.inner_match(no, 9).string() + " " +
      Calls.inner_match(not no, 9).string() + " " +
      Calls.inner_match(no, 3).string() + " " +
      Calls.pick_inner(AddsField(4)).string())
    env.out.print("later_trait " + Calls.later_trait(one - 1).string() + " " +
      Calls.later_trait(one).string() + " " +
      Calls.later_trait(one + 1).string() + " " +
      Calls.later_trait(one + 2).string() + " " +
      Calls.add(AddsTwice(4), 3).string())
    env.out.print("replaced_number " + Calls.replaced_number(one).string() +
      " " + Calls.replaced_number(one + 1).string() + " " +
      Calls.replaced_number(one + 2).string() + " " +
      Calls.replaced_number(one + 3).string())
