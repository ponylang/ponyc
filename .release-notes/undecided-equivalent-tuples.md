## Report an error if `ponyc` can't tell whether tuples in a union are equivalent

Two tuples in a union become one tuple if they're subtypes of each other, such as `(WidthFirst, U8)` and `(HeightFirst, U8)` where `WidthFirst` and `HeightFirst` are interfaces with the same methods. They only stay apart if one tuple can't have the elements of both. `ponyc` can't always find out whether two tuples are subtypes of each other. One case is two generic interfaces that get bigger with each method call:

```pony
interface val Grow1[A]
  fun next(): Grow1[Array[A] val]

interface val Grow2[A]
  fun next(): Grow2[Array[A] val]

primitive Example
  fun apply(x: ((Grow1[U8], U8) | (Grow2[U8], U8))) => None
```

`ponyc` accepted this program, and treated the tuples as two different types. Now it's an error:

```
can't tell whether the tuples in ((Grow1[U8 val] val, U8 val) | (Grow2[U8 val] val, U8 val)) are equivalent
```

You also get it if you don't write the union, but an alias or a trait with type arguments gives you one.

To fix it, use the same interface in both tuples. If you need to know which of the two a value is, give the tuples another element that tells them apart:

```pony
primitive First
primitive Second

primitive Example
  fun apply(x: ((Grow1[U8], U8, First) | (Grow2[U8], U8, Second))) => None
```
