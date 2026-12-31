## Fix valid matches on tuples with many union elements being rejected

A `match` on a tuple with many union elements was treated as not exhaustive, even when its cases covered every value. This now compiles:

```pony
type E is (String | U8)

primitive P
  fun f(x: (E, E, E, E, E, E, E, E, E)): String =>
    match \exhaustive\ x
    | (let s: String, _, _, _, _, _, _, _, _) => s
    | (let n: U8, _, _, _, _, _, _, _, _) => n.string()
    end
```

This could happen when the types in the elements gave more than 256 combinations, such as nine elements with two types each. `Bool` counted as two types, and a type parameter could count as the types in its constraint. A table with a case for each of 300 combinations was rejected too. Now an element that no case looks at makes no difference, and such a table compiles. There's still a limit for a match whose cases divide a tuple into very many parts. It works differently from the old one, so in rare cases a match that compiled before can reach it: one with dozens of cases that each look at a few elements of a tuple with ten or more elements, or a table with thousands of cases. If a match marked `\exhaustive\` reaches the limit, the error says so. Add an `else`, or try the cases in another order.

Capturing a tuple that has a large tuple inside it could also fail with "this capture violates capabilities", although every value could be captured safely. That compiles now too.

If you added an `else` or an extra case to one of these matches to get around the error, you now get an error that it's unreachable. Remove it. A match like this without an `else` no longer has `None` as a possible result, so code that handles that `None` can give an error too.

The same can happen for a small tuple if a type parameter in it has an intersection as its constraint, such as `[T: ((A | B | C) & SomeTrait)]`. If `A` is a class that isn't a `SomeTrait`, `T` can't be an `A`. A match with cases for `B` and `C` used to need an `else` as well, and now that `else` is an error.
