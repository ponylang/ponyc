## Reject an interface that inherits a `\noalloc\` method

An interface can't declare a `\noalloc\` method, but it could inherit one from a trait it provides, and a `\noalloc\` method could then call that method through the interface:

```pony
trait T
  fun \noalloc\ f(): U64

interface I is T

primitive P
  fun \noalloc\ call_i(i: I): U64 => i.f()
```

Any type with an `f(): U64` method satisfies `I`, whether or not its `f` allocates. So the call in `call_i` could allocate. `interface I is T` is now a compile error: `interface I inherits the 'noalloc' method f, but interfaces can't have 'noalloc' methods`. Use a trait instead of an interface when its methods must be `\noalloc\`. If you need structural typing, remove `is T` from the interface and declare the methods you need without `\noalloc\`.
