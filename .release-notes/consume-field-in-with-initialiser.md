## Allow consuming a field in a `with` initialiser of an assignment that reassigns it

An assignment that reassigns a field can now consume that field in one of its `with` block's initialisers. Before, the compiler rejected this with `consuming a field is only allowed if it is reassigned in the same expression`, even though the assignment gives the field a new value. This also works for the fields of an object literal and the captures of a lambda.

```pony
class Res
  fun dispose() => None

class Foo
  var s: String iso = recover iso String end

  fun ref m() =>
    s = (with r = make_res(consume s) do None end; recover iso String end)

  fun make_res(x: String iso): Res => Res
```

The rest of the assignment follows the same rules as for any other consume of that field. Code can't read the field, including from the `with` object's `dispose()` or another called method. Code can't leave the assignment through an error from a partial call, or through `return`, `break`, or `continue`, before the field gets its new value.

Two cases are still rejected, now with `identifier 's' is consumed when the loop exits`: consuming a field in a `for` loop's iterator, and consuming a field in a `with` initialiser of an assignment that runs a `for` loop, or a loop with a `try` inside it, after the `consume`.
