## Fix `iftype` mishandling package-qualified types named like a type parameter

When a type parameter's constraint was a type from another package with the parameter's name, such as `A: p.A`, an `iftype` or an `iftype` specialization guard on that parameter lost the constraint. Inside the `then` branch or the guarded method, the parameter was constrained only by the type on the right of `<:`, so calling a method of `p.A` failed with an error such as `couldn't find 'foo' in 'Stringable'`. ponyc now keeps the constraint:

```pony
use p = "pkg"

class G[A: p.A #read]
  fun f(a: A): U8 =>
    iftype A <: Stringable #read then a.foo() + 1 else a.foo() end
```

The subtype in an `iftype`, or in an `iftype` specialization guard, must be a type parameter or a tuple of type parameters. When the subtype was a package-qualified type, such as `iftype p.A <: Stringable #read`, and a type parameter with the same name was in scope, ponyc treated the type as that parameter: it narrowed the parameter, and the program compiled. ponyc now rejects a package-qualified subtype with an error that the subtype must be a type parameter or a tuple of type parameters. To narrow the type parameter, write its own name:

```pony
// Before
iftype p.A <: Stringable #read then a.string() else "" end

// After
iftype A <: Stringable #read then a.string() else "" end
```
