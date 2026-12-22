## Fix `iftype` method specializations in object literals

An object literal couldn't define a method that has `iftype` specializations. `ponyc` accepted the literal and then rejected any call to the method:

```pony
actor Main
  new create(env: Env) =>
    let o = object
      fun name[A: Any val](): String => "other"
      fun name[A: Any val](): String iftype A <: U8 => "U8"
    end
    env.out.print(o.name[U8]())
```

```
main.pony:7:20: couldn't find 'name' in anonymous type
```

When the literal provided a trait or interface that declares the method without a body, the literal was rejected with "no body found for method 'name'".

When the trait or interface had a body for the method, `ponyc` didn't report an error. It ignored the literal's methods and used the trait's:

```pony
trait val Named
  fun name[A: Any val](): String => "trait"

actor Main
  new create(env: Env) =>
    let o = object val is Named
      fun name[A: Any val](): String => "other"
      fun name[A: Any val](): String iftype A <: U8 => "U8"
    end
    env.out.print(o.name[U8]())
```

This printed `trait`. It now prints `U8`, and the first program compiles and prints `U8` too.

`ponyc` now also checks these methods the way it checks a class's methods. A parameter or local in the literal can't have the same name as the method, and the methods must match the trait or interface that the literal provides. Some literals that compiled before are now rejected for one of those reasons. A literal also now matches an interface that declares the same methods, even when the literal doesn't list it, so a `match` can take a different case.
