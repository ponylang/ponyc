## Fix valid matches rejected for a union with an `iso^` or `trn^` member

When a `match` consumes its operand, one case can use the value in its guard, fail, and leave the same object to a later case. `ponyc` gives an error if the capabilities in the two cases can't refer to one object. A variable or a parameter with the type `(C iso^ | C val)` always holds a `C val`, but the check used the `C iso^` too. So this match failed with "these capabilities can't alias one object":

```pony
class C
  new iso create() => None

primitive P
  fun small(c: C box): Bool => false

  fun f(x: C iso): U8 =>
    match consume x
    | let c: (C iso^ | C val) if small(c) => 1
    | let c: C val => 2
    end
```

It compiles now. The same is true if the parameter of an `eq` method has such a type, and the match uses a value with that method as a pattern.

A match that isn't safe is still an error. In this example, the second case can't be `let c: C iso`, because the first case holds the same object as a `C val` and gives it to `small`, which could keep it.
