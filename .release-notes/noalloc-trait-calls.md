## Fix release builds rejecting some `\noalloc\` calls through a trait

A `\noalloc\` method can call another `\noalloc\` method through a trait. Some of these calls type checked, but failed at link time in a release build. This happened with a trait that five or more types in the program implement:

```pony
trait T
  fun \noalloc\ f(): U64

class C1 is T
  fun \noalloc\ f(): U64 => 1

// C2, C3, C4 and C5 look the same.

primitive P
  fun \noalloc\ call(t: T): U64 => t.f()
```

The error said `function 'P_box_call_oW' is marked \noalloc\ but performs an indirect call (bare lambda)`, although the program has no bare lambda. It could also happen with fewer types, for example when the method was a bare method or had a tuple of numbers as a parameter. These programs now compile.

A `\noalloc\` method can also call a method that isn't `\noalloc\`, if that method doesn't allocate. When such a method makes a call through a trait, an interface, a union or an intersection, release builds still reject it if the call can run a method that isn't `\noalloc\`. The error for that no longer mentions a bare lambda. It says `performs a virtual call that can allocate`, or `performs a message send` when `ponyc` finds a behaviour that the call can run.
