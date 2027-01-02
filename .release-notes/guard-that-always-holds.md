## Fix `iftype` guards that always hold because two type parameters are the same

With `[Z: C #read, Y: Z]` and a class `C`, `Y` has to be the same type as `Z`. So the guard of this inherited method holds for every `K`:

```pony
class C

interface Get[X: Any #any]
  fun box get(): X

trait T[A, P]
  fun f(): U8
  fun f(): U8 iftype A <: P => 1

class K[Z: C #read, Y: Z, A: Get[Z] val] is T[A, Get[Y] val]
```

`ponyc` didn't see that, and gave the error "no body found for method 'f'". It compiles now.

A guard that always holds makes its method the default. So these programs change too:

- If `K` has its own `f` without a guard, that one runs. It replaces the inherited method.
- If `K` inherits two bodies for the default, `ponyc` reports that it needs to know which one to use. A method with a guard that always holds in `K` itself doesn't decide that. Add a method without a guard, or leave out the guard.
