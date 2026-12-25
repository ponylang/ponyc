## Fix rejection of `this` in a constructor when an argument sets the last field

In a constructor, you can call a `ref` method on `this` or pass it as a `ref` once every field has a value. The arguments of a call run before the call uses `this`, so one of them can set the last field. `ponyc` rejected that when the argument set the field in every case of an exhaustive `match` without an `else`:

```pony
primitive Red
primitive Blue

class Paint
  var code: U8

  new create(color: (Red | Blue)) =>
    mix(match color | Red => code = 1; U8(1) | Blue => code = 2; U8(2) end)

  fun ref mix(n: U8): U8 => n
```

This failed with "receiver type is not a subtype of target type". It now compiles. So do `this~mix(match ... end)` and `palette_of(this).count = match ... end`, where `palette_of` takes a `Paint ref`.

The program can still be rejected if `this` is the value of an `if` or another control expression, is in a tuple, is matched on, is the receiver of a `.>` call to a `tag` method whose result you use, or sets an inferred type. Set the field in an earlier statement there.
