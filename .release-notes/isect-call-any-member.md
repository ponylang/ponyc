## Fix valid method calls on intersection types being rejected

A value of an intersection type has the methods of every type in it. For a call that writes its type arguments, the compiler checked only one of those methods. If that one couldn't take the type arguments, the call was an error, even when another type in the intersection had a method that could. In this example, the constraint of `NeedsNew.f` has a constructor, so `f` needs a concrete type as its type argument, and `Make` is an interface. `TakesAny.f` takes any type argument, so the call is valid:

```pony
interface val Make
  new val create()

interface NeedsNew
  fun f[A: Make val](): (U32 | None)

interface TakesAny
  fun f[A: Any val](): (U32 | String)

primitive Call
  fun apply(x: (NeedsNew box & TakesAny box)): (U32 | String) =>
    x.f[Make val]()
```

This call was an error, but it compiled with the types in the other order: `(TakesAny box & NeedsNew box)`. Both now compile.

A call on a union that contains an intersection, such as `((A & B) | C)`, had the same problem, also without type arguments. The compiler checked only one method for `(A & B)`. The call was an error when the signatures of that method and `C`'s weren't compatible, even when those of the other method and `C`'s were. The call now compiles if either method is compatible.

For a method with type parameters, this works only when the call writes at least one type argument. When the compiler infers them all from the arguments of the call, or uses the defaults for all of them, it still checks only one of the methods.

The `\noalloc\` check had a related problem. A `\noalloc\` method could make a generic call on an intersection when only one type's method was `\noalloc\`, even if that method couldn't take the call's type arguments. The object could then run a method that allocates. That call is now an error.
