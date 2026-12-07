## Fix a single `iftype` specialization ignoring its guard

A method with an `iftype` guard and no default method compiled, and calls to it ran the specialization whatever the type argument was:

```pony
class C[A: Any val]
  fun f(): U8 iftype A <: U8 => 1

actor Main
  new create(env: Env) =>
    env.out.print(C[U32].f().string())   // printed 1
```

This now fails to compile with "'f' has an iftype specialization but no default method (without a guard)". Two or more specializations with no default were already rejected.

A specialization whose default comes from a trait also ignored its guard: the class's method replaced the trait's default. It now joins that default, so the trait's method runs when the guard doesn't match:

```pony
trait T
  fun f(): U8 => 0

class C[A: Any val] is T
  fun f(): U8 iftype A <: U8 => 1
```

`C[U8].f()` returns `1`, and `C[U32].f()` now returns `0` instead of `1`.

Some programs that compiled before are now rejected. If a trait's method is abstract and the type writes or inherits only a specialization, `ponyc` reports "no body found for method". If two traits each provide a default and the type adds a specialization, it reports "multiple possible bodies for method". If a type adds a specialization to a plain default from one trait, and another trait in its provides list brings a method group with its own specialization, the type is rejected with "multiple possible bodies for method" when the plain default's trait comes first in the provides list. Putting the trait that brings the method group first works around this. In the other cases, write a default method in the type.
