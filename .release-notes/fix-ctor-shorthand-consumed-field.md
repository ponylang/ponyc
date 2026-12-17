## Fix constructor shorthand on a consumed field

When a method, constructor, or field initialiser consumed a `var` field of `this` and reassigned it with constructor shorthand in the same expression, the compiler rejected the program with "Cannot reference consumed field or a field of the same type after consume or in any function called." Constructor shorthand uses only the field's type and does not read the field, so these programs are valid. They now compile.

```pony
class C
  new iso create() => None

class Holder
  var f: C iso = recover C end

  fun ref reset() =>
    f = (consume f; f.create())
```

Constructor shorthand on a consumed field of `this` also compiles through `this.f.create()`, with type arguments, on a field whose type is an actor, and on captured `var` fields inside lambda bodies and object-literal methods. A constructor call on a field of `this` before the `consume` in the same expression, such as `f = Take(f.create(), consume f)`, also compiles now.
