## Require a type parameter used as a viewpoint to be one concrete type

A type parameter on the left side of `->` now has to be one concrete type that something can be read through. Its declared constraint needs a class, actor, primitive or struct, or a trait or interface that has a constructor. Its capability can't be `tag`, or a set that has `tag` in it, such as `#any`.

`ponyc` used to take any type parameter there. If the type argument was a tuple, a union or a `tag`, the compiler could crash or generate wrong code. This program crashed it:

```pony
class Label

class Reader[T: Any #any]
  fun box read(x: T->Label ref) => None

actor Main
  new create(env: Env) =>
    let reader: Reader[(String, U64)] = Reader[(String, U64)]
    reader.read(Label)
```

`ponyc` now rejects `T->Label ref`. A program that was fine can need a change too. If the type parameter is always one class, name the class in the constraint. Before:

```pony
class Label
class Person
  let label: Label = Label

primitive Show
  fun label[T](x: T): (T->Label | None) =>
    iftype T <: Person #read then
      x.label
    end
```

After:

```pony
class Label
class Person
  let label: Label = Label

primitive Show
  fun label[T: Person #read](x: T): T->Label =>
    x.label
```

If `T` has to take other types too, read the field through a local that has the class as its type:

```pony
primitive Show
  fun label[T](x: T): (Label box | None) =>
    iftype T <: Person #read then
      let person: Person box = consume x
      person.label
    end
```

A union constraint such as `(Person ref | Person val)` isn't enough. Use a capability set, such as `Person #read`.

Reading a field of a value whose type is `T`, such as `x.label`, also needs a declared constraint that is one concrete type, because the field's type is a viewpoint through `T`. An `iftype` can't provide that. The rule doesn't change which methods you can call on `x`.

For a viewpoint that you write, an `iftype` can rule out `tag`. With `T: Person #any`, you can write `T->Label` inside `iftype T <: Person #read`. To read a field there, use a local as above.

If the constraint can't name one type, make the whole viewpoint the type parameter. Before:

```pony
interface Source[T: Any #any, A: Any #any]
  fun get(): T->A
```

After:

```pony
interface SourceOf[R: #any*]
  fun get(): R

type Source[T: Any #any, A: Any #any] is SourceOf[T->A]
```

The type parameters of a type alias can have any constraint. `ponyc` checks the type arguments wherever the alias is used, so `Source[Person, Label]` compiles and `Source[Person tag, Label]` doesn't.

A lambda type in a type alias is an exception. In `type Read[T: Any #any] is {(T->Label)}`, `T` needs a constraint such as `Person #read`.

A viewpoint inside a lambda, a lambda type or an object literal doesn't have the narrowing of an `iftype` around it. There, the declared constraint has to rule out `tag`.

A written `tag->` is an error too, because nothing can be read through a `tag`.
