## Fix valid programs rejected because of a `repeat` condition that can't run

When the body of a `repeat` loop always leaves the loop, its `until` condition never runs. `ponyc` still applied two rules to the code in such a condition, and rejected valid programs because of it.

The first rule is about a method that you call while a field is consumed. That method can't use the field. Here, `helper` never does, because the loop always returns before its condition:

```pony
class Box
  var f: String iso = recover String end

  fun ref helper(s: String iso): String iso^ =>
    repeat
      return recover String end
    until
      f.size() == 0
    end

  fun ref update() =>
    f = helper(consume f)
```

Before, this failed with "Cannot reference consumed field or a field of the same type after consume or in any function called." Now it compiles.

The second rule is that `runtime_override_defaults`, and the methods it calls, can only call functions on primitives. Before, a call that breaks this rule got the error "the runtime_override_defaults method of the Main actor can only call functions on primitives", even in a condition that can't run. Now it compiles there.
