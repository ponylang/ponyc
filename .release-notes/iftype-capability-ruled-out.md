## Fix compiler crash when an `iftype` condition rules out a type parameter's capability

ponyc could crash if an `iftype` condition was an intersection and you used a value of the type parameter in the branch:

```pony
trait T

class C is T
  fun box me(): this->C => this

primitive P
  fun f[A: C trn](a: A) =>
    iftype A <: (C box & T #read) then a.me() end
```

`A` is a `trn`, but `#read` is only `ref`, `val` or `box`. That left no capability for `a`, and ponyc crashed on the call. Other uses of `a`, such as `consume a` as an argument, gave an error like `A ^ is not a subtype of A trn ^`.

`a` is now a `trn` in the branch, as it is outside of it, and the call and the other uses above compile.

No type argument takes the branch above. The crash also happened in a branch that can run: with `iftype A! <: (C box & T #read)`, a `C trn` takes the branch, because an alias of a `trn` is a `box`.

A method guard had the same problem when the `#read` came from another type parameter. With `[A: C trn, Z: T #read]`, the guard `iftype A <: (C box & Z)` gave the error `specialization parameter type does not match the default`. It compiles now.

Some code in a branch like this compiled before and is an error now, as it is in any other branch. Two kinds were unsafe. You could return `consume a` as an `A^` when `a` was only an `A!`, which gave you a second `trn` to the same object. And a value of another type parameter could be used as a `val` when it was a `trn`, if that type parameter was narrowed to a union with `A`.

The others weren't unsafe, but you need to change them:

- An `as` that isn't needed, such as `a as C box`.
- A pattern that can never match, or that would need to check a capability at run time, such as `let b: C val`. It never matched before.
- An `else` on a `match` that covers every value.

```pony
// Before
match a | let b: C box => b.me() else None end

// After
match a | let b: C box => b.me() end
```
