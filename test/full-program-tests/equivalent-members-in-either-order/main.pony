"""
`I1` and `I2` are subtypes of each other, but they have different parameter
names. A union of both has both, in either order. A call with positional
arguments passes them in the order written, and an array of the union matches an
array of either interface. A tuple with an `I1` and one with an `I2` are also
subtypes of each other, and an array of a union of both tuples can be used as an
array of either one, so its elements need the same layout. A lambda and an
array literal get their types from both members. A union of a type parameter and
its machine word constraint is stored as the machine word, and bare lambdas that
are combined are called through a C function pointer.
"""
use @pony_exitcode[None](code: I32)

interface val I1
  fun f(a: U8, b: U8): U8

interface val I2
  fun f(b: U8, a: U8): U8

interface val I1A
  fun apply(a: U8, b: U8): U8

interface val I2A
  fun apply(b: U8, a: U8): U8

interface val Find1
  fun apply(): (I1 | None)

interface val Find2
  fun apply(): (I2 | None)

type T1 is (I1, U8)
type T2 is (I2, U8)

class val C
  new val create() => None
  fun f(x: U8, y: U8): U8 => (x * 10) + y

struct S[A: Any val]
  let v: U8

  new create(v': U8) => v = v'

primitive Other

actor Main
  new create(env: Env) =>
    let c = C
    let ok =
      (call_12(c) == 79) and (call_21(c) == 79)
        and (join(env.args.size() > 0, c, c) == 79)
        and is_i1(Array[(I1 | I2)]) and is_i1(Array[(I2 | I1)])
        and is_i1(Array[I1]) and is_i1(Array[I2])
        and is_union(Array[(I1 | I2)]) and is_union(Array[(I2 | I1)])
        and is_union(Array[I1]) and is_union(Array[I2])
        and not is_i1(Other) and not is_union(Other)
        and (tuples(c) == 77) and (tuple_aliases(c) == 77)
        and (lambdas(9) == 11)
        and found({()(c) => c}) and found_reversed({()(c) => c})
        and (literals(c) == 79)
        and (words[U8](7, 9, true) == 779) and (words[U8](7, 9, false) == 979)
        and bools[Bool](true, false)
        and (bare(c, true) == 79) and (bare(c, false) == 97)
        and (structs() == 79)
    @pony_exitcode(if ok then 1 else 0 end)

  fun call_12(x: (I1 | I2)): U8 =>
    x.f(7, 9)

  fun call_21(x: (I2 | I1)): U8 =>
    x.f(7, 9)

  fun join(first: Bool, x: I1, y: I2): U8 =>
    (if first then x else y end).f(7, 9)

  fun tuples(c: C): U8 =>
    let one = Array[(I1, U8)]
    push_tuple(one, (c, 77))
    try one(0)?._2 else 0 end

  fun push_tuple(a: Array[((I1, U8) | (I2, U8))], x: (I2, U8)) =>
    a.push(x)

  fun tuple_aliases(c: C): U8 =>
    let one = Array[T1]
    push_tuple_alias(one, (c, 77))
    try one(0)?._2 else 0 end

  fun push_tuple_alias(a: Array[(T1 | T2)], x: T2) =>
    a.push(x)

  fun found(find: (Find1 | Find2)): Bool =>
    find() isnt None

  fun found_reversed(find: (Find2 | Find1)): Bool =>
    find() isnt None

  fun literals(c: C): U8 =>
    let a: (Array[{(I2): U8} val] | Array[{(I1): U8} val]) =
      [{(x) => x.f(7, 9) }]
    try a(0)?(c) else 0 end

  fun words[A: U8](a: A, u: U8, first: Bool): U32 =>
    let x = if first then a else u end
    let xs: (Array[U8] | Array[A]) = [a; u]
    try
      (x.u32() * 100) + (xs(0)?.u32() * 10) + xs(1)?.u32()
    else
      0
    end

  fun bools[B: Bool](a: B, b: Bool): Bool =>
    let xs = [a; b]
    try xs(0)? and not xs(1)? else false end

  fun bare(c: C, first: Bool): U8 =>
    let a: @{(I1): U8} = @{(x: I1): U8 => x.f(7, 9) }
    let b: @{(I2): U8} = @{(x: I2): U8 => x.f(9, 7) }
    (if first then a else b end)(c)

  fun structs(): U8 =>
    let xs: (Array[S[I1]] | Array[S[I2]]) = [as S[I1]: S[I1](7); S[I2](9)]
    // A union can't have a struct, so xs(0)? is an error.
    let ys: Array[S[I1]] = xs
    try (ys(0)?.v * 10) + ys(1)?.v else 0 end

  fun lambdas(b: U8): U8 =>
    """
    The `b` in the lambda is the one here, not the parameter that is `_`.
    """
    let x: (I2A | I1A) = {(_, y) => b + y}
    x(1, 2)

  fun is_i1(x: (Array[I1] | Other)): Bool =>
    match \exhaustive\ x
    | let a: Array[I1] => true
    | Other => false
    end

  fun is_union(x: (Array[(I2 | I1)] | Other)): Bool =>
    match \exhaustive\ x
    | let a: Array[(I1 | I2)] => true
    | Other => false
    end
