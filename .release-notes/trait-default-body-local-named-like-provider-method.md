## Fix `can't reuse name` for a trait method's parameter or local named like a provider's method

A parameter or local in a trait's or interface's method could not have the same name as a method of a type that provides the trait or interface. The trait compiled, but the compiler rejected each type that provided the trait and had a method of that name. The `can't reuse name` error pointed at the parameter or local in the trait. The name is now allowed, and the trait's method uses its own parameter or local:

```pony
trait T
  fun f(): U8 =>
    let y: U8 = 1
    y

class C is T
  fun y(): U8 => 2
```

`C.f()` returns `1`. A parameter or local in a method that a type declares itself is still an error when it has the same name as a method the type gets from a trait.
