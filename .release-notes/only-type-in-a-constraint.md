## Fix valid type arguments rejected for a constraint that only one type can meet

Some constraints leave only one type that a type argument can be. With `X: (String val & V)`, `X` can only be `String val`. `ponyc` already used that for values, but it didn't when `X` is the constraint of another type parameter, so it rejected valid programs such as this one:

```pony
class Two[A: Any #any, B: A]

primitive P
  fun f[X: (String val & V), V: Any val](): (Two[X, String val] | None) =>
    None

actor Main
  new create(env: Env) =>
    P.f[String val, Any val]()
```

The constraint of `B` is `X` here, and `String val` fits it. That program compiles now.

`ponyc` also didn't treat `Array[X]` and `Array[String val]` as the same type in such a method. Now it does, and you can use one as the other. A `match` or an `as` that tells them apart no longer compiles. This program compiled before, and now it gives the error "match is exhaustive, the else clause is unreachable":

```pony
primitive P
  fun f[X: (String val & V), V: Any val](a: Array[String val]): U8 =>
    match a
    | let x: Array[X] => 1
    else
      2
    end
```

The `else` never ran, so you can remove it:

```pony
primitive P
  fun f[X: (String val & V), V: Any val](a: Array[String val]): U8 =>
    match a
    | let x: Array[X] => 1
    end
```
