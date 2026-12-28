## Recover constructor calls in more positions with a declared type

Automatic constructor recovery previously applied only to assignments, direct call arguments, and `iftype` branches. Constructor calls in method results, `return` expressions, default arguments, array literal elements with an explicit or inferred element type, and multi-statement sequences ending in a constructor call failed to compile unless wrapped in an explicit `recover` block. The same happened for constructor calls in branches of `if`, `ifdef`, `match`, `try`, `with`, `while`, and `repeat` expressions, including loop bodies, `break` values, and `else` clauses.

Automatic constructor recovery now applies in all of those positions, as well as for viewpoint-adapted named target types whose instantiations all have readable viewpoint origins and yield the same single concrete capability and ephemerality (such as `A->Foo ref` inside `iftype A <: Key val`):

```pony
class Key

class Foo
  new create() => None

class G[A: Key #read]
  fun result(): Foo val => Foo

  fun early_return(flag: Bool): Foo val =>
    if flag then return Foo end
    Foo

  fun default_arg(x: Foo val = Foo) => None

  fun branches(flag: Bool): Foo val =>
    if flag then Foo else Foo end

  fun array_elem(): Array[Foo val] =>
    [as Foo val: Foo]

  fun narrowed_viewpoint(fallback: A->Foo ref): A->Foo ref =>
    iftype A <: Key val then Foo else fallback end
```

Automatic constructor recovery does not apply to FFI call arguments or to ordinary partial-application arguments captured in untyped fields (such as `this~take(Foo)()`).
