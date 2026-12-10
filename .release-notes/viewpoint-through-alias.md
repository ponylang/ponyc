## Fix type aliases on either side of a viewpoint arrow

A type alias whose body is a type parameter was rejected on the left side of a viewpoint arrow with "only 'this', refcaps, and type parameters can be viewpoints". Pony now accepts such an alias there. `Id[A]->Foo ref` means the same as `A->Foo ref`:

```pony
type Id[T] is T

class Foo
  fun f[A: Foo #read](x: Id[A]->Foo ref): A->Foo ref => x
```

A type alias on the right side of a viewpoint arrow wasn't checked against its constraints, so code with a type argument outside the alias's constraint compiled. Pony now checks type arguments against their constraints on both sides of a viewpoint arrow, as it does everywhere else, and that code no longer compiles:

```pony
type C[T: Foo val] is T

class Foo
  fun f(x: box->C[Foo ref]) => None  // error: type argument is outside its constraint
```
