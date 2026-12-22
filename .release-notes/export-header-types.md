## Fix wrong types in the C header for `\c_api\` types

The C header that `ponyc` writes for a `\c_api\` type could declare a method with types that differ from the method's own types. In this example, the header declared `void* Numbers_add_one(void* x)`, but the function takes and returns a `double`:

```pony
type Real8 is F64

primitive \c_api\ Numbers
  fun add_one(x: Real8): Real8 => x + 1
```

This happened when the type of a parameter or a result was an alias for a number type, a viewpoint of a type parameter such as `this->A`, or a union that is a number for the given type arguments, such as `(A | U64)` when `A` is `U64`. It also happened when a method had `iftype` specializations and a condition used a type parameter or `this` inside another type, as in `iftype A <: Array[B] val`. The header could then have the types of a different specialization from the one that `ponyc` exports. The header now has the types of the exported method.

If a parameter was a `None`, the header wasn't valid C. The parameter is now a `void*`. If a method used a `USize`, the header needed `size_t` but didn't include `<stddef.h>`. Now it does.

As documented, a method with a tuple in its signature isn't exported. That now includes a tuple behind an alias or a viewpoint. If a `\c_api\` class, struct or actor has only methods like that, you now get the error that it has no exportable methods.

`ponyc` crashed if a `\c_api\` type alias was for a number type or `Bool`. It now reports an error.

`ponyc` ignored `\c_api\` on a type alias for another type alias. The header had none of the type's methods, and there was no error. `Boxed` is now exported like any other alias for a class:

```pony
class Box[A: Any val]
  let _value: A
  new val create(value: A) => _value = value
  fun get(): A => _value

type BoxOf[A: Any val] is Box[A]

type \c_api\ Boxed is BoxOf[U64]
```

If the other alias is for a type that can't be exported, such as a union, a tuple or a trait, you now get an error.
