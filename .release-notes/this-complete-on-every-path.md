## Fix valid uses of `this` rejected in constructors that set every field

In a constructor, `this` is a `tag` until every field has a value. The compiler could keep it a `tag` after every path through the code had set every field, such as after an exhaustive `match`, or after a `repeat` loop whose condition sets the last field:

```pony
primitive Red
primitive Blue

class Paint
  var code: U8

  new create(color: (Red | Blue)) =>
    match color
    | Red => code = 1
    | Blue => code = 2
    end
    mix()

  fun ref mix() => code = code + 1
```

This failed with "receiver type is not a subtype of target type". Now it compiles.

If your code depended on `this` being a `tag` in such a place, it can stop compiling, because the compiler now infers `ref` there. Here, `paints` used to be an `Array[Paint tag]`, which is what `Gallery.show` takes. Now it's an `Array[Paint ref]`, and the call is an error:

```pony
    match color
    | Red => code = 1
    | Blue => code = 2
    end
    let paints = [this]
    Gallery.show(paints)
```

To keep that type, write it:

```pony
    let paints: Array[Paint tag] = [this]
    Gallery.show(paints)
```

The reverse can happen after an `and` or `or` whose right operand sets the last field. That operand might not run, so `this` is a `tag` there, but the compiler could infer `ref`. In this constructor, both branches of the `if` used to have the type `(Paint ref, Paint ref)`. Now one is `(Paint tag, Paint ref)` and the other is `(Paint ref, Paint tag)`, and `._1` is an error, because a union of tuples has no elements:

```pony
  new mixed(flag: Bool, other: Paint) =>
    flag and (code = 1; true)
    let first: Paint tag = (if flag then (this, other) else (other, this) end)._1
    code = 2
```

Choose the element in each branch:

```pony
    let first: Paint tag = if flag then this else other end
```

One unusual kind of valid code can stop compiling: an expression that uses `this`, and that also sets the last field in the right operand of an `and` or `or` that isn't `Bool`'s. An example is a call on `this` whose argument sets the field. Here `mask` is a `U8`, and `mix_with` is a `fun ref` that takes one:

```pony
    mix_with(mask and (code = 1; U8(3)))
```

Set the field in an earlier statement:

```pony
    let m = mask and (code = 1; U8(3))
    mix_with(m)
```
