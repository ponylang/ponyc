## Fix lambdas and object literals rejected when they use a field that every path has set

In a constructor, `ponyc` rejected a lambda or an object literal that used a field which a `match` had set, even when the `match` covered every case and each case set the field:

```pony
primitive Low
primitive High

class Limit
  let _value: U8
  let _show: {(): U8} val

  new create(level: (Low | High)) =>
    match level
    | Low => _value = 1
    | High => _value = 9
    end
    _show = {() => _value}

  fun show(): U8 => _show()

actor Main
  new create(env: Env) =>
    env.out.print(Limit(High).show().string())
```

This program failed with "can't use an undefined variable in an expression" at `_value` in the lambda. It now compiles and prints `9`. A case can also leave the constructor, with `error`, or with `return` after it sets the field. `ponyc` also no longer rejects a lambda or an object literal that uses a field with no value in the condition of a `repeat` loop whose body always leaves the loop, because nothing runs that condition.

A lambda or an object literal that captures a field which some path hasn't set is an error. When a lambda's body uses the field directly, or its capture list names the field without a value, as in `{()(_value) => _value}`, the error is now "can't capture field "_value" before it's initialized", as it is for an object literal's methods. Before, it was "can't use an undefined variable in an expression". A bare lambda can't capture anything, so there the error is now "can't find declaration of '_value'". When a lambda captures more than one such field, each one gets an error.

The compiler now reports this error after type checking, so `ponyc --pass=expr` and pony-lint no longer report it. When a program also has an error that the compiler finds earlier, such as a type error, the compiler reports that error and doesn't report this one until you fix it.

When the field is declared after the field initialiser that holds the lambda, the error is now "declaration of '_value' appears after use", as it is for an object literal.
