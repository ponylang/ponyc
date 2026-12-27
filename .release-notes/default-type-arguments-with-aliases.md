## Fix errors and crashes with a type alias in a default type argument

When you leave out a type argument, `ponyc` fills in the default. If the default has a viewpoint such as `box->X`, or `X!` or `X^`, and `X` is a type alias from another package, valid programs could fail to compile. This one got the error "can't find definition of '_Hidden'":

```pony
// In package "tree"
type Node[Y: Any #any] is (_Hidden | Y)

class _Hidden
```

```pony
use "tree"

class Pair[X: Any #any, Z: Any #any = Array[box->X]]

actor Main
  new create(env: Env) =>
    None

  fun f(a: Pair[Node[String]]) => None
```

It happened when the alias uses a private type of its package, or when you `use` the package with a name. This program now compiles.

The result could also depend on the order of the declarations. If the alias was declared after its use, a default such as `X->String` could crash the compiler, and a default that aliases another default could get the wrong capability. Now the order doesn't matter, unless the alias is recursive or leaves out type arguments itself.

The compiler also crashed or ran out of memory if the alias was one that isn't allowed, such as `type A is B` with `type B is A`. You now get the error for the alias: "type alias 'A' can't be infinitely recursive".
