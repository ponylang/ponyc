## Fix `recover` rejecting branches with different capabilities of the same struct

`ponyc` rejected a control flow expression in the result of a `recover` if its branches had different capabilities of the same struct. This includes `Pointer`, which is a struct. The error said that a struct can't be a member of a union type. For example, this was an error, but it compiled if `S` was a class:

```pony
struct S
  new create() => None

primitive P
  fun make(c: Bool, p: S val): S val =>
    recover val if c then S else p end end
```

It compiles now, because both branches are an `S val` when the `recover` ends.

Some expressions that compile with a class are still an error with a struct:

- An `if` or another control flow expression in a tuple, unless you use `recover val`, `recover box` or `recover tag`. For example, `recover (if c then S else p end, U8(1)) end` is an error. Write `recover val` there, or write `recover S end` in the branch.
- In a `recover` without a capability, a branch that is an `iso` beside a branch that is a `val` or a `box`. If the `iso` is a local variable or a parameter, consume it. If it is the result of a method, change the method's return type to `S iso^`.
- A control flow expression in an array literal without an element type. For example, `recover val [if c then S else p end] end` is an error. Write the element type: `recover val [as S val: if c then S else p end] end`.
