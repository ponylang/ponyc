## Require an unguarded declaration in a trait or interface with `iftype` specializations

A trait or interface could declare an `iftype` specialization of a method without an unguarded declaration of that method. `ponyc` now rejects such a trait or interface. Every type that declares or inherits a specialization of a method must also declare or inherit an unguarded declaration of the method. This rule now includes traits and interfaces.

This program compiled before:

```pony
trait Sizer[A: Any val]
  fun size(): USize iftype A <: U8 => 1

class Bytes is Sizer[U8]
```

`ponyc` now rejects `Sizer`: "'size' has an iftype specialization but no default method (without a guard)". To fix it, add the unguarded declaration to the trait or interface, with or without a body:

```pony
trait Sizer[A: Any val]
  fun size(): USize
  fun size(): USize iftype A <: U8 => 1

class Bytes is Sizer[U8]
```

The trait or interface can also inherit the unguarded declaration from a trait or interface that it lists after `is`:

```pony
interface HasSize
  fun size(): USize

trait Sizer[A: Any val] is HasSize
  fun size(): USize iftype A <: U8 => 1

class Bytes is Sizer[U8]
```
