## Fix auto-recovery accepting `box` method calls on `iso` fields in `box` methods

In a `box` method, an `iso` field is a `tag`, so the method can't call the field's `box` methods. The compiler accepted such a call anyway when it had no arguments and its result wasn't used:

```pony
class Counter
  var count: U64 = 0
  fun box check() => None

class Holder
  let counter: Counter iso = recover Counter end

  fun box f() =>
    counter.check()
```

The compiler now rejects this call. In a `ref` method, the field is an `iso`, and the call still compiles:

```pony
  fun ref f() =>
    counter.check()
```

A lambda's method is `box` by default, so the compiler also rejects this call on a captured `iso`:

```pony
{()(counter = consume counter) => counter.check() }
```

Put `ref` before the lambda's parameters instead. The lambda then no longer fits a type whose method is `box`, such as `{()}`:

```pony
{ref()(counter = consume counter) => counter.check() }
```

Generic code had the same problem with a viewpoint that can be `box->iso` or `iso->box`. Examples are `A->Counter iso` with `A: Any #read`, `iso->B` with `B: Counter #read`, and `A->B` with `A: Any iso` and `B: Counter box`. Such a value can be a `tag` for an object that another actor is changing, so an accepted call could read the object while the other actor changed it. The compiler now rejects those calls too.

A few safe generic calls are also rejected. With `B: (Counter ref | Counter val)`, `iso->B` can never be a `tag`, but the compiler checks `B` as if it could also be `box`, so it rejects a `box` method call on that value.
