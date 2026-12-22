## Fix field initialisers using the type parameters of constructors

A field initialiser could use the type parameters of a constructor. This compiled as long as each constructor had a type parameter called `Bar`:

```pony
class Foo
  let x: Any = Array[Bar]

  new create[Bar]() => None
```

It could also not reuse the names of those type parameters. A lambda or an object literal in the initialiser could not have a type parameter called `Bar`:

```pony
class Foo
  let x: Any = {[Bar](b: Bar) => None}

  new create[Bar]() => None
```

A field initialiser is not part of any constructor. The first program is now an error, "can't find definition of 'Bar'", and the second one compiles.

In a constructor's own code, a type parameter of a lambda type, or of a lambda or object literal inside another one, now can't have the name of one of the constructor's type parameters, or a name that differs from one only by case. The same goes for every other method. `ponyc` used to accept the name when the lambda type or the outer literal didn't use the constructor's type parameter:

```pony
class Foo
  new create[Bar]() =>
    {() => {[Bar]() => None}}
```

This is now an error, "can't reuse name 'Bar'". Give one of the two another name:

```pony
class Foo
  new create[Bar]() =>
    {() => {[Baz]() => None}}
```

## Report an error in a field initialiser once

`ponyc` reported an error in a field initialiser again for each constructor of the type. With two constructors, this program had the same error twice, at the same position:

```pony
class Foo
  let x: U64 = nope

  new create() => None
  new other() => None
```

Each error is now reported once.
