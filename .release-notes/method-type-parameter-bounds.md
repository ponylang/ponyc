## Fix wrong type parameter bounds in generic methods

When a type parameter of a method was bounded by a type parameter of the class or interface around it, or by another type parameter of the method, `ponyc` could use the wrong bound and reject a valid program. In this one, `Z` can only be a `String`, so a `Give[String]` is a `Pick[String]`, but `ponyc` said it wasn't:

```pony
interface Pick[Q: Any val]
  fun box pick[Z: Q](z: Z): Q

class Give[A: Any val]
  new create() => None
  fun box pick[Z: A](z: Z): Z => z

actor Main
  new create(env: Env) =>
    let p: Pick[String] box = Give[String]
    env.out.print(p.pick[String]("picked"))
```

The same mistake affected `match`. An `Any box` that held a `Give[String]` didn't match `| let p: Pick[String] box`. It does now, so a `match` with such a pattern can take a different branch than it did before.

`ponyc` also accepted some generic methods that it should have rejected, because it used a type parameter of one method in place of another's. The programs could crash, or change a `val`. In this method, `z` can be mutable, so `z.m` can return a mutable `C`, but `ponyc` let the method use the result as a `C val`:

```pony
class C
  var n: U64 = 1

class I
  let c: C = C

  fun box m[Z: I #read](z: Z, v: I val): this->C =>
    let x: C val = z.m[I val](v, v)
    c
```

In this one, `Keep[A].same` returns the value that the `Keep` was made with, and not the value that it is called with, so a `Keep[A]` isn't a `Same`:

```pony
interface val Same
  fun box same[A: Any val](a: A): A =>
    let s: Same = Keep[A](a)
    a

class val Keep[X: Any val]
  let _x: X
  new val create(x: X) => _x = x
  fun box same[A: Any val](a: A): X => _x
```

Both are now errors.

For the same reason, `ponyc` rejected some valid calls. Here `r.g()` has the type that `r.f` takes for `a`, but this was an error:

```pony
class X

interface I
  fun box g(): this->X
  fun box f[A: I #read](r: A, a: this->X) =>
    r.f[C](C, r.g())

class C
  let _x: X = X
  fun box g(): this->X => _x
  fun box f[A: I #read](r: A, a: this->X) => None
```

`ponyc` also gave up too early on some recursive types in a `match`, an `as` or an `iftype` condition, and then treated a type as if it didn't fit. Here a `Three` is a `Two`, but the `match` took the `else`:

```pony
interface val Two[A: Any val, B: Any val]
  fun next(): Two[B, A]

class val Three[A: Any val, B: Any val, C: Any val]
  new val create() => None
  fun next(): Three[B, C, A] => Three[B, C, A]

actor Main
  new create(env: Env) =>
    let x: (Three[U8, U16, U32] | None) = Three[U8, U16, U32]
    match x
    | let t: Two[U8, U16] => env.out.print("a Two")
    else
      env.out.print("not a Two")
    end
```

It prints `a Two` now. In the same way, an `iftype` or a method with an `iftype` guard can now run the branch or the specialization that it skipped before. You get an error if that branch has the wrong type for the method's result.

If `ponyc` still can't tell whether a value can have the pattern's type, it no longer assumes that it can't. So a pattern with a capability that the value doesn't have is an error there. That can be a pattern that would never match, but only with types that take many steps to compare.

Some valid conversions to an interface are errors now, because the check takes too many steps. They need an interface with a recursive method that rotates its type parameters, where those are bounded by the interface's. This one rotates three:

```pony
interface val Turn[A: Any val, B: Any val, C: Any val]
  fun next[X: A, Y: B, Z: C](): Turn[Y, Z, X]
```

Converting a class to `Turn` still works. A conversion is an error if the type parameters need more than 31 steps to get back to their first order. That happens when a method rotates 32 type parameters, or three groups of 3, 4 and 5.
