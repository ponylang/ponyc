## Fix wrong code when a type alias is declared after code that depends on it

`ponyc` reduces `type ReadC is (C ref | C box)` to `C box`, because `C ref` is a subtype of `C box`. When such an alias was declared after code that depended on it, `ponyc` could treat it as the longer union in some places and as `C box` in others. A program that compiled could then crash, use a wrong value, or modify a `val`:

```pony
class C
  var n: U32 = 1

actor Main
  new create(env: Env) =>
    let v: C val = recover val C end
    let w: C ref = P[C ref].f(v)
    w.n = 99
    // Printed 99. Now the program is rejected.
    env.out.print(v.n.string())

type ReadC is (C ref | C box)

primitive P[A: ReadC]
  fun f(b: C box): A => b
```

Where you declare an alias like `ReadC` no longer changes what a program means. Some programs that `ponyc` rejected because of where an alias was declared now compile.

Other programs no longer compile. With `ReadC` as a constraint or in the `iftype` guard of a method, `ponyc` could accept `C ref` if the alias was declared late. A constraint or guard of `C box` doesn't accept `C ref`, even though `C ref` is a subtype of `C box`, so `C ref` now never fits. A type argument that doesn't fit a constraint is an error, and a call uses the method without the guard if the guard doesn't match. To accept both in a constraint, use a capability set such as `C #read`, which also accepts `C val`:

```pony
// Before
primitive P[A: ReadC]

// After
primitive P[A: C #read]
```

To accept both in a guard, name both:

```pony
// Before
fun f(): String iftype A <: ReadC => "read"

// After
fun f(): String iftype A <: C ref or A <: C box => "read"
```

It is also an error now if `ponyc` can't decide whether a member of a type alias is redundant, because the answer depends on the alias itself, directly or through other aliases. For example, `C` is an `I` only if `A` has the member `C ref`, and then that member is redundant:

```pony
interface I
  fun f[X: C ref](x: X): None

class C
  fun f[X: A](x: X): None => None

type A is (C ref | I box)
```
