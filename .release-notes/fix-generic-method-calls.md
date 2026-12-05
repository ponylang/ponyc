## Fix `\noalloc\` checks and chained calls for generic methods

ponyc aborted when a `\noalloc\` method called a generic method through an interface or trait:

```pony
interface Runnable
  fun run[A](): U32

class C
  fun \noalloc\ go(r: Runnable): U32 =>
    r.run[U8]()
```

ponyc now reports "a 'noalloc' method cannot make a virtual call to a non-'noalloc' method". If the generic method is itself `\noalloc\`, the call now compiles.

A `\noalloc\` method could also call a generic behaviour through an interface, as in `n.notify[U8]()`, without the error that the same call to a non-generic behaviour gets. ponyc now reports it.

Assigning a chained call to a generic behaviour, as in `a.>b[U8]()`, to a variable of the actor's type failed with "right side must be a subtype of left side", and chaining another call on it failed with "can't lookup by name on a function type". Both now compile.
