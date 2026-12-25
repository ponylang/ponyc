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

`ponyc` also rejected some valid programs with guards, because it didn't use everything that the guards of two methods say together. Where both guards below hold, `Y` is an `A` and `A` is a `String`, so an `Echo[A]` is a `Text[A]`, but this was an error:

```pony
interface val Text[A: Any val]
  fun f[Y: A](y: Y): String iftype A <: String
  fun f[Y: A](y: Y): Any val

class val Echo[A: Any val]
  new val create() => None
  fun f[Y: A](y: Y): Y iftype Y <: Stringable val => y
  fun f[Y: A](y: Y): (Y | String) => "echo"

primitive Convert
  fun apply[A: Any val](e: Echo[A]): Text[A] => e
```
