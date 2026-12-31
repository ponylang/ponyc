## Accept structs and bare lambdas as type arguments in more places

`Array` and `Pointer` can have a struct or a bare lambda type as their type argument, but `ponyc` rejected the same type argument for the types that go with an array. You could make an `Array[S]`, but you couldn't write the type of its `values()`. These now accept one too: `ArrayKeys`, `ArrayValues`, `ArrayPairs`, `Iterator`, `ReadElement`, `ReadSeq`, `ResizableSeq` and `Seq`.

`ponyc` also rejected a struct or a bare lambda type as a type argument of every generic type alias, whatever the alias stood for. Now it checks the type that the alias stands for:

```pony
struct S
  var n: U64 = 3

type Many[A] is Array[A]
type Null[A] is NullablePointer[A]
type OrNone[A] is (A | None)

primitive P
  fun values(many: Many[S]): Iterator[S] => many.values()
  fun null(): Null[S] => Null[S].none()

  // Still an error, because a struct can't be a member of a union.
  // fun or_none(): OrNone[S] => None
```

A tuple with a bare lambda in it can now be a type argument of any generic type or method whose constraint it meets, as a tuple with a struct in it already could. `Any` doesn't allow one: a tuple is an `Any` only when each of its elements is, and a bare lambda isn't.

```pony
type F is @{(U64): U64}

class Box[A]
  let value: A
  new create(value': A) => value = consume value'

primitive P
  fun wrap(f: F): Box[(F, U8)] => Box[(F, U8)]((f, 1))
```
