## Fix unsafe captures of a type parameter that can be a union

When a `match` can bind one object twice, the capabilities of the two captures must be able to refer to the same object. `ponyc` didn't check that for a type parameter whose type argument can be a union. In this method, `T` can be `(C ref | C val)`, so `a` can be a `C ref` while `b` is a `C val`:

```pony
interface Named
  fun name(): String

class C
  fun name(): String => "C"

primitive P
  fun f[T: Named #read](x: Any iso): String =>
    match consume x
    | (let a: T, let b: T) => a.name() + b.name()
    else
      "no match"
    end
```

The method compiled. It's now a compile error, even if the program only uses type arguments that aren't unions. The same goes for two cases of a `match` that capture a type parameter, if the guard of the first one can keep the object.

A type argument can't be a union if the constraint is a class, as in `[T: C #read]`, or a trait or an interface with a constructor. An intersection with one of those works too. A union in the constraint, such as `(C ref | C val)`, doesn't.

If you can't use one of those, use a constraint whose capabilities can all refer to the same object, such as `Named val`, `Named box`, `Named ref` or `Named #share`. These accept fewer type arguments. `Named box` doesn't accept a `C ref`, for example.
