## Fix false errors for lambda types that need an `iftype`

In an `iftype` branch, `ponyc` ignored the condition inside a lambda type. This gave the error "type argument is outside its constraint", and now it compiles:

```pony
trait val Foo
class val C[T: Foo]

primitive P
  fun f[A: Any val]() =>
    iftype A <: Foo then
      let l: ({(C[A])} val | None) = None
    end
```

This also applies to bare lambda types, such as `@{(C[A]): None}`.

`ponyc` also missed an error in some lambda types with a type parameter of their own. If no capability fits the constraint of that type parameter, that's now an error, as it is for other types. In this program, `X` has to be a `C val` and a `C ref` at the same time:

```pony
class C

primitive P
  fun f[A: Any #any]() =>
    iftype A <: Any val then
      let l: ({[X: (A & C ref)](X)} val | None) = None
    end
```

This gives the error "type parameter constraint has no valid capability". Write a constraint that some capability fits, such as `(A & C val)`.
