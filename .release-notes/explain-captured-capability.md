## Explain when a box function is the reason that a value is box

In a `box` function, a `ref` field of `this` is `box`. A lambda or an object literal in that function gets it as `box` too, so it can't change the object in the field. The error didn't say that the function around the lambda was the reason:

```pony
class Foo
  let bar: Array[U64] = Array[U64].init(0, 1)

  fun foo() =>
    run({ref () ? => bar(0)? = 15})

  fun run(f: {ref () ?}) =>
    try f()? end
```

Now the error points at `fun foo()` and says that this would be possible if that function were `ref`. If the lambda would have to be `ref` too, the error says that as well and points at the capability to change.

You get the same kind of note for a value that doesn't fit where the program uses it: in an assignment, as an argument or as a result. An example is `let x: Array[U64] ref = bar` in a `box` function. `ponyc` only adds a note if the value would fit, or the call or the write would work, with that change.
