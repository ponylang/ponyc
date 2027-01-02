## Fix the type of a field's old value for some type parameters

If you replace a field of a `trn` or an `iso` object, you get the field's old value. If the field held a `trn`, the old value is a `val`. For a type parameter that can be either a `trn` or a `val`, `ponyc` gave the old value a weaker type. So it rejected programs like this one:

```pony
class C
class D

class Cell[A]
  var f: A
  new create(a: A) => f = consume a

primitive Swap
  fun apply[A: (C trn | D val)](cell: Cell[A] trn, next: A): Any val =>
    cell.f = consume next
```

Now it compiles, because the old value is a `val` for each type argument.
