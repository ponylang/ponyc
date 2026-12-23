## Fix call that passed arguments to the wrong parameters on a union of equivalent types

Two interfaces can be subtypes of each other and still have different parameter names. `ponyc` kept only one of them in a union, and which one depended on their order. So the order of the union changed what a call did:

```pony
interface val WidthFirst
  fun area(width: U32, height: U32): U32

interface val HeightFirst
  fun area(height: U32, width: U32): U32

primitive P
  fun apply(x: (WidthFirst | HeightFirst)): U32 =>
    // Passed 2 as the first argument. With (HeightFirst | WidthFirst), passed 3.
    x.area(where width = 2, height = 3)
```

`ponyc` now keeps both types, and reports an error for this call in either order, because the types don't agree on which parameter is `width`. To fix the error, pass the arguments by position.

This applies to equivalent types: two types that are subtypes of each other but aren't the same type. Other examples are `Array[WidthFirst]` and `Array[HeightFirst]`, and a type parameter `A` and `Point` where `Point` is a class and `A: Point`. It applies wherever `ponyc` makes a union, including from a type in the program, from a type argument, and from the values of an `if`, a `match` or an array literal. It also applies to the intersection that an `iftype` such as `iftype A <: (WidthFirst & HeightFirst)` gives its value. A lambda or an array literal whose expected type is a union of equivalent types now gets its types from all of them, unless it would get equivalent structs or bare lambda types, which can't be in a union.

Two types that are only written differently, such as `Array[(U8 | None)]` and `Array[(None | U8)]`, are still one type.

The order can still matter in two cases. A union keeps only one of two equivalent tuples, such as `(WidthFirst, U8)` and `(HeightFirst, U8)`. And if two equivalent types have the same method with equivalent result types, the result of a call is the result type of the first one. For example, `x(0)?` is a `WidthFirst` when `x` is an `(Array[WidthFirst] | Array[HeightFirst])`.

Some code that compiled before now gives an error, because the type of a value is a union of equivalent types:

- You can't read or assign a field of a union. Give the value one of the types first:

```pony
// Before
fun x_of[A: Point](a: A, p: Point): U32 =>
  (if a.is_valid() then a else p end).x

// After
fun x_of[A: Point](a: A, p: Point): U32 =>
  let point: Point = if a.is_valid() then a else p end
  point.x
```

- A condition has to be a `Bool`. Where `B: Bool`, the union of `B` and `Bool` isn't one:

```pony
// Before
fun either[B: Bool](first: Bool, a: B, b: Bool): U8 =>
  if (if first then a else b end) then 1 else 0 end

// After
fun either[B: Bool](first: Bool, a: B, b: Bool): U8 =>
  let c: Bool = if first then a else b end
  if c then 1 else 0 end
```

- You can't call a constructor through an alias for a union, or use a union as the type argument for a type parameter that needs a constructor. Use one of the types:

```pony
type Either[A: Point] is (A | Point)

// Before
fun make[A: Point](): Point => Either[A]

// After
fun make[A: Point](): Point => Point
```

- `ponyc` can't infer `T` for a parameter such as `a: Array[T]` when the argument is a union of `Array[WidthFirst]` and `Array[HeightFirst]`. Give the argument one of the types first, or write the type argument:

```pony
// Before
fun count(first: Bool, a: Array[WidthFirst], b: Array[HeightFirst]): USize =>
  size_of(if first then a else b end)

// After
fun count(first: Bool, a: Array[WidthFirst], b: Array[HeightFirst]): USize =>
  size_of[WidthFirst](if first then a else b end)
```

- A struct can't be a member of a union, so the branches of an `if` or a `match`, or the elements of an array literal, can't be equivalent structs. `Pointer` and `NullablePointer` are structs. For an `if` or a `match`, assign a value to a variable of the type you want first. For an array literal, write the type:

```pony
// Before
fun widths(first: Bool, a: Pointer[WidthFirst], b: Pointer[HeightFirst]) =>
  let one = if first then a else b end
  let both = [a; b]

// After
fun widths(first: Bool, a: Pointer[WidthFirst], b: Pointer[HeightFirst]) =>
  let c: Pointer[WidthFirst] = b
  let one = if first then a else c end
  let both = [as Pointer[WidthFirst]: a; b]
```

- An array literal also needs a type if its elements have equivalent bare lambda types:

```pony
// Before
fun calls(a: @{(WidthFirst): U8}, b: @{(HeightFirst): U8}) =>
  let both = [a; b]

// After
fun calls(a: @{(WidthFirst): U8}, b: @{(HeightFirst): U8}) =>
  let both = [as @{(WidthFirst): U8}: a; b]
```

- A lambda needs written types if the expected types give it equivalent structs or equivalent bare lambda types. This applies to its parameters and to its result, as in `{(): Pointer[WidthFirst] => Pointer[WidthFirst]}`:

```pony
interface val UseWidth
  fun apply(p: Pointer[WidthFirst]): Bool

interface val UseHeight
  fun apply(p: Pointer[HeightFirst]): Bool

// Before
let f: (UseWidth | UseHeight) = {(p) => p.is_null()}

// After
let f: (UseWidth | UseHeight) = {(p: Pointer[WidthFirst]) => p.is_null()}
```

- A number such as `7` needs one type. Where `A: U8`, `ponyc` can't choose between `A` and `U8`. This is also true for a number in an array literal or a lambda whose expected type has both, such as `(Array[A] | Array[U8])`:

```pony
// Before
fun pick[A: U8](n: U8, a: A, u: U8): String =>
  (match n | 0 => a | 1 => u else 7 end).string()

// After
fun pick[A: U8](n: U8, a: A, u: U8): String =>
  (match n | 0 => a | 1 => u else U8(7) end).string()
```

## Fix a lambda's `_` parameter hiding a variable outside the lambda

`ponyc` gave a lambda parameter written as `_` the name of the parameter in the expected type. That name then hid a variable with the same name outside the lambda. This printed 3 and now prints 11:

```pony
interface val Combine
  fun apply(b: U32, a: U32): U32

actor Main
  new create(env: Env) =>
    let b: U32 = 9
    let f: Combine = {(_, x) => b + x}
    env.out.print(f(1, 2).string())
```

If there is no `b` outside the lambda, using `b` in it is now an error. Name the parameter `b` instead:

```pony
// Before
let f: Combine = {(_, x) => b + x}

// After
let f: Combine = {(b, x) => b + x}
```
