## Fix valid specializations rejected when a type parameter is constrained by a narrowed one

`ponyc` rejected some types that provide a trait whose method has an `iftype` guard, with "type does not implement its provides list". It could happen when the type got the method through a second trait, and the constraint of one of the method's type parameters is a type parameter of the trait.

```pony
trait val Source[P: Any #any]
  fun convert[X: P](from: P): (X | None) => None
  fun convert[X: P](from: P): (X | None) iftype P <: U8 => None

trait val NamedSource[P: Any #any] is Source[P]

primitive Numbers[P: Any #any] is NamedSource[P]
```

`Numbers` has the methods that `NamedSource` asks for, because both get them from `Source`. This compiles now.
