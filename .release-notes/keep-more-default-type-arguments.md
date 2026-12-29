## Keep the default type argument in two more kinds of calls

If you leave out a type argument that has a default, `ponyc` uses the default when the arguments fit it. There were two kinds of calls where it didn't, and most of them were errors.

The first one is a call to a generic method from inside that method, or to a generic class's constructor from inside that class:

```pony
primitive P
  fun h[Y: Any val, X: Any val = (Y | None)](
    y: Y,
    again: Bool,
    x: (X | None) = None)
  =>
    if again then
      // This was an error: could not infer the type arguments of 'h'
      h(x, false)
    end
```

The second one is an argument with a number literal in one branch and a constructor call in another:

```pony
interface val AddsU8
  fun add(y: U8): U8

class C is AddsU8
  new create() => None
  fun add(y: U8): U8 => y

primitive Q
  fun two[X: Any val = AddsU8](x: X, y: X): X => x

  fun g(k: Bool): AddsU8 =>
    // This was an error: type argument is outside its constraint
    two(C, if k then 1 else C end)
```

Some calls of the first kind compiled before, with the type of the argument in place of the default. They get the default now, like the same call from anywhere else. That can break your code in two ways. If your code needs the old type, for example because the type parameter is in the result type, it no longer compiles. It's also an error if the default gets bigger with each call. This program compiled before. Now the second type argument of the inner call is `Named[X]`, with the `X` of the outer call, so each call has a bigger type than the one before. `ponyc` reports that it reached the maximum type instantiation depth:

```pony
interface val Named[T: Any val]
  fun name(): String

class CV
  new val create() => None
  fun name(): String => "CV"

primitive R
  fun h[Y: Any val, X: Any val = Named[Y]](y: Y, x: X, again: Bool): None =>
    if again then
      h(x, CV, false)
    end

actor Main
  new create(env: Env) =>
    R.h[U8, String](1, "a", true)
```

To get the old type arguments back, write them:

```pony
      h[X, CV val](x, CV, false)
```
