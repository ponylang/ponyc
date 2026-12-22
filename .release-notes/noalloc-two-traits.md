## Fix some `\noalloc\` violations going unreported depending on the order of calls

If a class implemented the same method of two traits, and only one of the two trait methods was `\noalloc\`, `ponyc` could miss an allocation in a call through that trait:

```pony
trait T1
  fun ref f(n: U128): U64

trait T2
  fun \noalloc\ ref f(n: U128): U64

class C is (T1 & T2)
  var last: Any val = None
  fun \noalloc\ ref f(n: Any val): U64 =>
    last = n
    1
```

A call to `f` on a `C` through `T2` allocates memory, because the `U128` has to be boxed to become an `Any val`. Whether `ponyc` reported that in a release build depended on the order of the calls in the program. The order doesn't matter anymore.

Some programs that compiled before are now rejected because of this. To fix one, change the class's own method so that its parameters and result don't have to be boxed for a call through the trait. In the example, `C.f` can take a `U128`, and `last` can be a `U128` too, so that storing it doesn't allocate either.

The reverse could happen too. If a call went through an intersection of two traits, `ponyc` could report an allocation in a class that implemented only the trait without `\noalloc\`. It doesn't do that anymore.
