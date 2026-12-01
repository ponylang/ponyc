## Fix a result tuple that duplicates an `iso` or `trn` reference

When a method's result is a tuple, the compiler consumes each local or parameter that is an element of that tuple. Before this fix, if two elements of the tuple referred to the same local or parameter, the compiler consumed both. The method then gave its caller two `iso` or `trn` references to one object. Now the compiler consumes neither of them, so code like this no longer compiles:

```pony
primitive P
  fun dup(x: String iso): (String iso^, String iso^) =>
    (x, x)
```

The same rule applies when another element of the tuple consumes the local or parameter, or assigns a new value to it. Some safe code also no longer compiles. For an `iso` parameter `x`, `(x, x)` is now an error when the result type is `(String val, String val)` or `(String iso^, String tag)`. So is `(y = recover String end, y)` for an `iso` local `y`. To keep this code, consume the variable once into the type you need, make the alias before you consume the variable, or do the assignment before you make the tuple.

Before:

```pony
primitive P
  fun vals(x: String iso): (String val, String val) =>
    (x, x)

  fun unique_and_tag(x: String iso): (String iso^, String tag) =>
    (x, x)

  fun replace(x: String iso): (String iso^, String iso^) =>
    var y: String iso = consume x
    (y = recover String end, y)
```

After:

```pony
primitive P
  fun vals(x: String iso): (String val, String val) =>
    let v: String val = consume x
    (v, v)

  fun unique_and_tag(x: String iso): (String iso^, String tag) =>
    let t: String tag = x
    (consume x, t)

  fun replace(x: String iso): (String iso^, String iso^) =>
    var y: String iso = consume x
    let old: String iso = y = recover String end
    (consume old, y)
```
