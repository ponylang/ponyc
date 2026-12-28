## Fix constructor calls not being recovered in an `iftype` inside other control flow

`ponyc` now recovers a constructor call at the end of a branch of an `iftype` when that `iftype` is inside an `if`, a `match`, a loop or another control flow expression, and the value goes to a declared type. Before, this program was an error:

```pony
class Foo
  new create() => None

primitive P[A]
  fun make(flag: Bool): Foo val =>
    if flag then
      iftype A <: U8 then Foo else Foo end
    else
      Foo
    end
```

The same goes for a struct, also if another branch is a `val` of the same struct.

You no longer need to write `recover Foo end` in the branches of such an `iftype`, unless the constructor call fits the declared type only because of the condition. For example, if the declared type is `A->Foo ref`, `if c then iftype A <: Key val then Foo else y end else y end` is still an error. Write `recover Foo end` in that branch.

`ponyc` also doesn't recover a constructor call in a branch of any control flow expression that is an argument of an FFI call, or of a method that you call on an `iso`. Write `recover Foo end` there too.
