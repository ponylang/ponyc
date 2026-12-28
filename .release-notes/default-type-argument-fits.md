## Fix default type arguments being dropped for arguments that fit them

When a call leaves out its type arguments, `ponyc` uses the default type argument if the arguments of the call fit it. The check was stricter than the one for a call with written type arguments, so `ponyc` rejected some calls that compiled as soon as you wrote out the default. That happened with three kinds of arguments:

- An `iftype` with a branch that fits only because of the condition of that branch.
- A constructor call such as `C` for a `C val` parameter, also in a branch of an `if`, a `match` or another control structure.
- A numeric literal that takes its type from another branch of an `iftype`.

These calls now compile:

```pony
class C
  new create() => None

primitive Example
  fun first[X: Any val = C val](x: X): X => x
  fun second[A: (U8 | String), X: Any val = A](a: A, x: X): X => x
  fun pair[A: (U8 | String), X: Any val = (A, Any val)](a: A, x: X, y: X): X =>
    x

  fun apply[A: (U8 | String)](a: A) =>
    let c: C val = first(C)
    let d: C val = first(if true then C else C end)
    let r: A = second(a, iftype A <: U8 then U8(1) else a end)
    let p: (A, Any val) =
      pair(a, iftype A <: U8 then (1, 2) else (a, U8(0)) end, (a, "hi"))
```

There are some exceptions:

- A constructor call like `C` has the type `C ref`, and it can become a `C val` for a parameter. If it only fits the default that way, and `C ref` is a valid type argument too, `ponyc` still uses `C ref`. With `fun any[X: Any #any = C val](x: X)`, `any(C)` still gives you a `C ref` for `X`.
- Two arguments with conflicting types for the same type parameter are still an error. With `fun both[X: Any val = C val](x: X, y: X)` and a `cv` that is a `C val`, you have to write `both[C val](C, cv)`.
- If the call also has an array literal or a lambda whose type depends on the type parameter `X`, `ponyc` can't check the whole call against the default for `X`. The same goes for a constructor with type parameters of its own that depend on `X`. `ponyc` then uses the type argument that it used before, unless the arguments that it can check already make the call an error with that one. With `fun list[X: Any #share = C val](x: X, y: Array[X])` and a `cv` that is a `C val`, `list(C, [cv])` still gives you a `C tag` for `X`.
- Nothing changes for a method call on a union or an intersection, or on a type parameter with one of those as its constraint. An `iftype` condition on a type parameter that already has a constraint makes that constraint an intersection too. With `m: (M1 | M2)`, a call like `m.first(C)` still needs the type argument, even if `first` has the same default in both types.
- An `iso` or `trn` receiver can only return some results, and so can one from outside a `recover`. If it can't return the result that the call has with the default, `ponyc` uses the type argument that it used before.
- A few other rare calls still need the type argument too, for example if the default is a union with another type parameter in it. With `fun un[X: Any val = Any val, Y: Any val = (X | U8)](x: X, y: Y)`, you have to write `un[Any val, (Any val | U8)](U8(1), C)`.

Some calls that already compiled get a different type argument than before, because the default is kept now. The type argument for a later type parameter can change too, if its default or its constraint names the type parameter that keeps its default. If your code needs the old type, for example because the type parameter is in the result type, it no longer compiles. It can also change what your program does without an error: if the method has an `iftype` on the type parameter, another branch can run. In rare cases, that branch isn't allowed where you make the call, for example if the call is in a `\noalloc\` method, and that's an error. It's also an error if generic methods then call each other with type arguments that never stop growing. Write the type argument to keep the old one. With this method in `Example`, `X` used to be `C tag` for `third(C)`, and now it's the default, `C val`:

```pony
fun third[X: Any #share = C val](x: X): Array[X] => [x]
```

Before:

```pony
let c: Array[C tag] = third(C)
```

After:

```pony
let c: Array[C tag] = third[C tag](C)
```

Partial applications still choose the type argument the way they did. `Example~third(C)` still gives you `C tag`. `Example~first(C)` is still an error, and so is `Example~first[C val](C)`, so write `Example~first(recover val C end)` instead.
