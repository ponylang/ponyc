"""
Each method assigns `x` on two paths. The path that runs also has a local `y`.
Neither one may change the other.

Keep the check of `y` and the `return` after it. Without the `return`, `x` and
`y` can keep their values even if the compiler gives them the same memory.
"""
use @qsort[None](base: Pointer[None] tag, count: USize, size: USize,
  compare: @{(Pointer[None], Pointer[None]): I32})

class Box
  let n: U64

  new create(n': U64) =>
    n = n'

actor Main
  new create(env: Env) =>
    let none = env.args.size() > 100
    let out = env.out

    out.print("if " + in_if(none).string())
    out.print("object " + object_in_if(none).string())
    out.print("other type " + other_type_in_if(none).string())
    out.print("declared first " + declared_first_in_if(none).string())
    out.print("match " + in_match(env.args.size()).string())
    out.print("try " + in_try(not none).string())
    out.print("repeat " + in_repeat_else(not none).string())
    out.print("address " + address_in_if(none).string())
    out.print("old value " + old_value_after_if(none).string())

  fun in_if(b: Bool): U64 =>
    var x: U64
    if b then
      x = 1
    else
      x = 2
      var y: U64 = 3
      if y == 0 then return 0 end
    end
    x

  fun object_in_if(b: Bool): U64 =>
    var x: Box
    if b then
      x = Box(1)
    else
      x = Box(2)
      var y: Box = Box(3)
      if y.n == 0 then return 0 end
    end
    x.n

  fun other_type_in_if(b: Bool): USize =>
    var x: String
    if b then
      x = "x"
    else
      x = "xx"
      var y: Array[U64] = [1; 2; 3]
      if y.size() == 0 then return 0 end
    end
    x.size()

  fun declared_first_in_if(b: Bool): USize =>
    var x: String
    if b then
      x = "x"
    else
      var y: Array[U64] = [1; 2]
      x = "xxx"
      if y.size() == 0 then return 0 end
      return y.size()
    end
    x.size()

  fun in_match(n: USize): U64 =>
    var x: U64
    match n
    | 100 => x = 1
    else
      x = 2
      var y: U64 = 3
      if y == 0 then return 0 end
    end
    x

  fun in_try(b: Bool): U64 =>
    var x: U64
    try
      if b then error end
      x = 1
    else
      x = 2
      var y: U64 = 3
      if y == 0 then return 0 end
    end
    x

  fun in_repeat_else(b: Bool): U64 =>
    var x: Box
    repeat
      if b then continue end
      x = Box(1)
      if x.n == 9 then return 9 end
    until true else
      x = Box(2)
      var y: Box = Box(3)
      if y.n == 0 then return 0 end
      return x.n
    end
    0

  fun address_in_if(b: Bool): U64 =>
    // C gets the address of both locals, so they stay on the stack in an
    // optimized build too.
    var x: (U64, U64, U64, U64)
    if b then
      x = (1, 1, 1, 1)
      @qsort(addressof x, 4, 8, Same~compare())
    else
      x = (2, 2, 2, 2)
      @qsort(addressof x, 4, 8, Same~compare())
      var y: (U64, U64, U64, U64) = (3, 3, 3, 3)
      @qsort(addressof y, 4, 8, Same~compare())
      if y._1 == 0 then return 0 end
    end
    x._1

  fun old_value_after_if(b: Bool): U64 =>
    // The assignment reads the old value of `x`, which the other path consumes.
    var x: (U64, U64, U64, U64) = (1, 1, 1, 1)
    @qsort(addressof x, 4, 8, Same~compare())
    if b then
      let y = consume x
      return y._1
    end
    let old = (x = (1, 1, 1, 1))
    old._1 + x._1

primitive Same
  fun @compare(a: Pointer[None], b: Pointer[None]): I32 => 0
