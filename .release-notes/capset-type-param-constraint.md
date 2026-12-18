## Fix accepting type arguments that fit only one capability of a type parameter's capability set

Take a type parameter `Z` with a capability-set constraint on a class, actor or primitive, or on a `&` constraint that includes one, such as `Z: A #any`. With `class C[X, Y: X]`, `C[Z, A ref]` gives `Y` a type argument that must be in the constraint `Z`. The compiler accepted `C[Z, A ref]` when the capability of `A ref` was any one of the capabilities in the set. But `Z`'s type argument has one capability, and it can be any of them. So when `Z` was `A iso`, an `A ref` could be turned into an `A iso`, and a program could change a `val` object:

```pony
class A
  var x: U64 = 0
  fun ref set(v: U64) => x = v

class C[X, Y: X]
  fun f(y: Y): X^ => consume y

primitive P
  fun h[Z: A #any](a: A ref): Z^ => C[Z, A ref].f(a)

actor Main
  new create(env: Env) =>
    let a: A ref = A
    let i: A iso = P.h[A iso](a)
    let v: A val = consume i
    a.set(42)
    env.out.print(v.x.string())
```

This printed `42`. A type argument for `Y` must now be in the constraint for every capability `Z`'s type argument can have, so the compiler rejects `C[Z, A ref]`, and the error includes:

```
type argument is outside its constraint
  A ref is not in constraint A iso: ref is not in constraint iso
  A ref is not in constraint Z #any: when the type argument is iso
```

The same check applies to inferred and default type arguments, to a type parameter given as the type argument, such as `C[Z, W]` with `W: A #read`, and to the type parameter constraints of a method that implements a trait method. A written capability-set constraint such as `class E[X: A #any]` still accepts `E[A ref]`, and `C[Z, Z]` still compiles.

To pass a type argument such as `A ref` for `Y`, first narrow `Z` to that one capability:

```pony
primitive P
  fun h[Z: A #any](a: A ref) =>
    iftype Z <: A ref then
      C[Z, A ref].f(a)
    end
```
