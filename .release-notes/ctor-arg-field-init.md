## Fix rejection of `this` in a constructor when call arguments set the last field

In a constructor, the arguments of a call run before the call uses its receiver, and earlier arguments run before later ones. When an expression uses `this` as a `ref` and an argument sets the last unset field, `ponyc` rejected the call in these cases:

- An argument that takes its type from the parameter sets the last field, such as an array literal, a lambda whose capture sets the field, a partial application, an `iftype`, or an `if` or `match` with bare lambda branches.
- A later argument sets the last field after an argument that takes its type from the parameter, such as a lambda.
- A generic call passes `this` after an argument that takes its type from the parameter, or after a named argument written in another order.

For example, this constructor failed with "argument not assignable to parameter":

```pony
primitive Red
primitive Blue

class Gallery
  fun ref mix(codes: Array[U8]) => None

primitive Galleries
  fun of(paint: Paint ref): Gallery => Gallery

class Paint
  var code: U8

  new create(color: (Red | Blue), flag: Bool, other: Paint ref) =>
    Galleries.of(if flag then this else other end)
      .mix([match color | Red => code = 1; U8(1) | Blue => code = 2; U8(2) end])
```

These calls now compile. When an array literal sets a field of `this` for a `val`, `iso`, or `trn` parameter, `ponyc` rejects the assignment because the literal is implicitly recovered and expressions inside it cannot assign to a field of `this`.
