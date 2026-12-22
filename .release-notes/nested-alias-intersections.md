## Fix slow compilation of nested type aliases that repeat an alias in an intersection

`ponyc` could take a very long time to compile a method with a parameter whose type was built from several levels of aliases, when each level used the one below twice in an `&`:

```pony
trait T1
trait T2

type A0 is (T1 val & T2 val)
type A1 is (A0 & A0)
type A2 is (A1 & A1)
// and so on
```

Each level took about four times as long as the one below it, and a method with an `A13` parameter took 45 seconds to compile. It now takes about a second.

Very deep aliases are still slow: past that depth, each level takes about twice as long as the one below it. A `match` on a type like this, or a type parameter constraint that uses one, still takes about four times as long for each level.
