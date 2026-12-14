use @pony_exitcode[None](code: I32)

// Two different integer types can have the same machine type, as I64 and U64
// do. Values of two different types never have the same identity. A capability
// or a type alias doesn't make a different type.

type MyInt is I64

primitive P
  fun same[A: Any val, B: Any val](a: A, b: B): Bool => a is b
  fun differ[A: Any val, B: Any val](a: A, b: B): Bool => a isnt b

actor Main
  new create(env: Env) =>
    @pony_exitcode(check())

  fun check(): I32 =>
    if P.same[I64, U64](0, 0) then return 1 end
    if P.same[U64, I64](0, 0) then return 2 end
    if P.same[ISize, I64](0, 0) then return 3 end
    if P.same[USize, U64](0, 0) then return 4 end
    if P.same[I32, U32](1, 1) then return 5 end
    if P.same[I16, U16](1, 1) then return 6 end
    if P.same[I8, U8](1, 1) then return 7 end
    if P.same[I128, U128](1, 1) then return 8 end
    if P.same[ISize, USize](1, 1) then return 9 end
    if P.same[ILong, ULong](1, 1) then return 10 end
    if P.same[ISize, I32](1, 1) then return 11 end
    if P.same[USize, U32](1, 1) then return 17 end
    if P.same[ILong, I64](1, 1) then return 12 end
    if P.same[ILong, I32](1, 1) then return 13 end
    if P.same[MyInt, U64](7, 7) then return 14 end
    if P.same[U64, MyInt](7, 7) then return 15 end
    if not P.differ[I64, U64](0, 0) then return 16 end

    if P.same[(I64, U8), (U64, U8)]((0, 1), (0, 1)) then return 20 end
    if P.same[((I64, Bool), U8), ((U64, Bool), U8)](((0, true), 1),
      ((0, true), 1))
    then
      return 21
    end
    if P.same[(MyInt, U8), (U64, U8)]((7, 1), (7, 1)) then return 22 end
    if not P.differ[(I64, U8), (U64, U8)]((0, 1), (0, 1)) then return 23 end

    // A tuple comparison needs no generic method.
    let ta: (I64, U8) = (0, 1)
    let tb: (U64, U8) = (0, 1)
    if ta is tb then return 24 end
    if not (ta isnt tb) then return 25 end

    if not P.same[I64, I64](7, 7) then return 30 end
    if P.same[I64, I64](7, 8) then return 31 end
    if P.differ[I64, I64](7, 7) then return 32 end
    if not P.same[ISize, ISize](7, 7) then return 33 end
    if not P.same[ILong, ILong](7, 7) then return 34 end
    if not P.same[Bool, Bool](true, true) then return 35 end
    if not P.same[MyInt, I64](7, 7) then return 36 end
    if not P.same[I64, MyInt](7, 7) then return 37 end
    if not P.same[MyInt, MyInt](7, 7) then return 38 end

    if not P.same[(I64, U8), (I64, U8)]((0, 1), (0, 1)) then return 40 end
    if P.same[(I64, U8), (I64, U8)]((0, 1), (0, 2)) then return 41 end
    if P.same[(I64, U8), (I64, U8)]((0, 1), (3, 1)) then return 42 end
    if not P.same[(MyInt, U8), (I64, U8)]((7, 1), (7, 1)) then return 43 end
    let tc: (I64, U8) = (0, 1)
    if not (ta is tc) then return 44 end

    let u: U32 = 5
    let ub: U32 box = u
    let ut: U32 tag = u
    if not (ub is ut) then return 50 end
    if not (ut is u) then return 51 end

    0
