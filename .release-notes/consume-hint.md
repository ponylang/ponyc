## Fix wrong suggestions to consume a value

When a value's type doesn't fit, `ponyc` can add this note to the error:

```text
this would be possible if the subcap were more ephemeral. Perhaps you meant to consume this variable
```

It added the note if any part of the type would fit after a `consume`, even if another part wouldn't. Here `consume x` doesn't help, because `x` can also be an `Inner val`:

```pony
class Inner

primitive P
  fun f(x: (Inner iso | Inner val)) =>
    let y: Inner iso = x
```

It also added the note where there is nothing to consume, such as for the result of a call, for a field that the method only reads or for a type argument.

Now `ponyc` adds the note only if the value would fit once its variables are consumed. That includes some places where the note was missing, such as a variable in a tuple that is matched. The note points to the value instead of to its type.
