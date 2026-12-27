## Join tuples that are subtypes of each other in a union

When a union had two tuples whose elements were subtypes of each other, `ponyc` kept one of the tuples and dropped the other. The order in which you wrote the union decided which one it kept.

In this example, `WidthFirst` and `HeightFirst` are subtypes of each other, but they give the parameters of `area` different names:

```pony
interface val WidthFirst
  fun area(width: U32, height: U32): U32

interface val HeightFirst
  fun area(height: U32, width: U32): U32

primitive Areas
  fun area(a: ((WidthFirst, U8) | (HeightFirst, U8))): U32 =>
    a._1.area(where width = 2, height = 3)
```

`ponyc` used the names from `WidthFirst`. With the tuples in the other order, it used the names from `HeightFirst`, and the same call passed its arguments in the other order. Now the type of `a` is `((WidthFirst | HeightFirst), U8)`, and the call is an error in both orders. Pass the arguments by position instead:

```pony
primitive Areas
  fun area(a: ((WidthFirst, U8) | (HeightFirst, U8))): U32 =>
    a._1.area(2, 3)
```

A struct, a pointer or a bare lambda can't be in a union, so two tuples with different ones can't become one tuple. The union now keeps both of them, and reading an element such as `a._1` is an error for a union of tuples. This compiled before and is now an error:

```pony
struct Box[A: Any val]
  new create() => None

primitive Numbers
  fun number(a: ((U8, Box[WidthFirst]) | (U8, Box[HeightFirst]))): U8 =>
    a._1
```

Give the value the type of one of the tuples first:

```pony
primitive Numbers
  fun number(a: ((U8, Box[WidthFirst]) | (U8, Box[HeightFirst]))): U8 =>
    let b: (U8, Box[WidthFirst]) = a
    b._1
```

`(let n, let b) = a` is also an error now. An `if` or a `match` whose branches give two such tuples still compiles, but its type is now the union of both, so you can't read an element of the result. `ponyc` also can't infer a type argument from the elements in which the two tuples differ.

If one tuple has an `Array[WidthFirst]` where the other one has an `Array[HeightFirst]`, that element of the new tuple is now an `(Array[WidthFirst] | Array[HeightFirst])`. `ponyc` can't infer a type argument from such a union, and you can't read a field from a union of two classes. Give the element one of the types first, such as `let array: Array[WidthFirst] = a._1`.
