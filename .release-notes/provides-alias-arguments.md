## Check the type arguments of an alias in a provides list

`ponyc` didn't check the type arguments of a type alias in the provides list of a class, struct, actor, primitive, trait, or interface. This program compiled, although `Foo` isn't an `A`:

```pony
class A
class Foo

trait Base

type Al[L: A #read] is Base

class Sub is Al[Foo]
```

`ponyc` now checks these type arguments, as it does for an alias anywhere else. For this program, it reports "type argument is outside its constraint". If you get this error, use a type argument that fits the constraint of the alias.

This also applies to an object literal in a branch of an `iftype`. The condition of the `iftype` doesn't apply to the provides list of the object literal, so `object is Al[X] end` is an error if `X` fits the constraint only because of the condition. `ponyc` already reported that error if the provides list named a trait or an interface directly.
