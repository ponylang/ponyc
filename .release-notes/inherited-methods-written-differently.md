## Fix false clashes between inherited methods whose types are written differently

A type can take one method from two traits or interfaces if the two signatures are the same. `ponyc` compared how they were written, and not the types. So these were all errors:

```pony
type Byte is U8

trait Order1
  fun f(): (U8 | String)
trait Order2
  fun f(): (String | U8)
trait Order is (Order1 & Order2)

trait Alias1
  fun f(): Byte
trait Alias2
  fun f(): U8
trait Alias is (Alias1 & Alias2)

trait Lambda1
  fun f(g: {(U8): U8})
trait Lambda2
  fun f(g: {(U8): U8})
trait Lambda is (Lambda1 & Lambda2)
```

The error was:

```
clashing definitions for method 'f' provided, local disambiguation required
```

`ponyc` compares the types now, so all three compile. A union of equivalent tuples is also the same type as the tuple that `ponyc` makes of it. That goes for the `iftype` condition of a specialization as well.

It's still a clash if the parameters have different names, if only one of them has a default argument, or if a call can infer a type argument with only one of the two methods. A recursive type alias and the type that it names are different types in a signature. The error shows both definitions now, and it says so if `ponyc` can't tell whether the two signatures are the same.
