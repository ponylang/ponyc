## Fix an inherited `iftype` specialization dropped next to a type's own default

A trait can declare an `iftype` specialization of a method without a default. When a class wrote its own default for that method, the class's default replaced the trait's specialization, so calls ran the default whatever the type argument was:

```pony
trait T[A: Any val]
  fun f(): U8 iftype A <: U8 => 1

class C[A: Any val] is T[A]
  fun f(): U8 => 0
```

`C[U8].f()` returned `0`. It now returns `1`: the trait's specialization joins the class's default, and `C[U32].f()` still returns `0`. Specializations from more than one trait each join the default the same way. So does a trait's specialization when the default comes from another trait and the class writes a specialization of its own. A class that writes both a default and a specialization still replaces every inherited specialization.

The order of a provides list no longer matters when one trait brings the specialization and another brings the default. `class C[A: Any val] is (WithDefault & WithSpecialization[A])` was rejected with "multiple possible bodies for method", while the other order compiled.

One kind of program that compiled before is now rejected. If two traits give a class different bodies for a specialization with the same guard, and the class writes its own default, both bodies were dropped and the default ran. `ponyc` now reports "multiple possible bodies for method f, local disambiguation required". Write the specialization in the class to choose a body.
