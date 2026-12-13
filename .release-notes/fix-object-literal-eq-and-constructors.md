## Fix `==` and constructors on object literals that are primitives or actors

An object literal with a behaviour is an actor. Any other object literal or lambda with no fields, no captures, and either no capability or a `val`, `box` or `tag` capability is a primitive. A lambda can take its capability from the lambda type it is assigned to.

`==` and `!=` on an object literal or lambda that is a primitive failed to compile with "argument not assignable to parameter". They now compile:

```pony
actor Main
  new create(env: Env) =>
    let p = object fun f(): U8 => 1 end
    let f = {() => None}
    env.out.print((p == p).string())
    env.out.print((f != f).string())
```

Such an object literal or lambda also works as a `match` pattern now, when the value that is matched is a `val`. `==` and `!=` on a bare lambda, a partial application or `__loc` still don't compile.

A constructor written in an object literal that is an actor returned a `ref` to the new actor. Code that held that `ref` could call the actor's `fun ref` methods and read its fields from another actor. Such a constructor now returns a `tag`, as a named actor's constructor does. Send the new actor a message in place of the call.

Before:

```pony
let a = object
  var n: U64 = 0
  new make() => n = 0
  be b() => n = n + 1
  fun ref bump(): U64 => n = n + 1
end
a.make().bump()
```

After:

```pony
let a = object
  var n: U64 = 0
  new make() => n = 0
  be b() => n = n + 1
end
a.make().b()
```

A constructor written in an object literal that is a primitive returned a `ref`, so a `fun val` method could not be called on its result. It now returns a `val`, as a named primitive's constructor does. A `fun ref` method can no longer be called on that result. Make the method a `fun box` or a `fun val`.

Before:

```pony
let p = object
  new make() => None
  fun ref g(): U8 => 1
end
p.make().g()
```

After:

```pony
let p = object
  new make() => None
  fun box g(): U8 => 1
end
p.make().g()
```

An object literal that is an actor or a primitive no longer provides an interface whose constructor is a `ref` constructor, such as `new make()`. A named actor or primitive doesn't either. Write `new tag make()` in the interface for an actor and `new val make()` for a primitive.

Before:

```pony
interface I
  new make()
  be b()

let a = object is I
  new make() => None
  be b() => None
end
```

After:

```pony
interface I
  new tag make()
  be b()

let a = object is I
  new make() => None
  be b() => None
end
```
