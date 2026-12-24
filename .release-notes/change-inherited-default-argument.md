## Change the default argument used by some calls through a trait

A trait can inherit a method from two traits that write the same default argument, but with a different value, because the default depends on a type argument. If you call the method through the trait that inherits it and leave out the argument, `ponyc` uses one of the two defaults. For some traits it now uses the other one, so the call can give a different result. This can happen when one of the declarations has an `iftype` guard that is always true for the type arguments in the provides list.

```pony
trait val Size
  new val create()
  fun bytes(): U32

primitive Small is Size
  fun bytes(): U32 => 8

primitive Large is Size
  fun bytes(): U32 => 16

trait Reader[A: Size val]
  fun read(count: U32 = A.create().bytes()): U32 => count

trait SmallReader[A: Size val] is Reader[A]
  fun read(count: U32 = A.create().bytes()): U32 iftype A <: Small

trait Both is (SmallReader[Small] & Reader[Large])
```

For a `Both`, `read()` used the default from `SmallReader[Small]`, which is 8. It now uses the default from `Reader[Large]`, which is 16.

To choose the default yourself, declare the method in the trait, with its body:

```pony
trait Both is (SmallReader[Small] & Reader[Large])
  fun read(count: U32 = Small.bytes()): U32 => count
```
