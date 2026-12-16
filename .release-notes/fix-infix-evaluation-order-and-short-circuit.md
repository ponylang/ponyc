## Evaluate infix binary operators left to right, check short-circuiting and/or, and fix aliased iso/trn auto-recovery

Pony now evaluates every infix binary operator from left to right. Explicit operator calls such as `a.add(b)`, `a.op_and(b)`, and `a.op_or(b)` evaluate their provided arguments before the receiver, matching ordinary method calls.

Infix `and` and `or` short-circuit only when the left operand has a static type that is a subtype of `Bool` (ignoring capability) and its `op_and` or `op_or` method is compatible with `Bool.op_and` or `Bool.op_or`. Explicit `a.op_and(b)` and `a.op_or(b)` calls, and generic calls whose type parameter has no `Bool` constraint, always evaluate both operands.

Before:

```pony
let ok = cond.op_and(may_fail()?)
```

After:

```pony
let ok = cond and may_fail()?
```

The compiler now tracks variable and field initialization, constructor field completeness, and consumption of variables, fields, and `this` across both paths of a short-circuiting `and` or `or`. Programs now fail to compile if they read a variable or field that only the right operand assigns or restores. Constructors also fail to compile if they use `this` or exit when only the right operand initializes a field.

The compiler now aliases the receiver of an infix binary operator before evaluating the right operand. The compiler skips this alias when the receiver (ignoring parentheses) is a local variable, parameter, or `this` that the right operand does not consume, reassign, or pass to `addressof`. As a result, the compiler may now reject an infix operator on a non-ephemeral `iso` or `trn` field or expression, or on a local, parameter, or `this` that the right operand consumes, reassigns, or passes to `addressof`. To update affected code, write an explicit method call, or move an `iso` or `trn` `var` field into a local variable with a destructive read. For a `var` local receiver that the right operand reassigns without reading it first, consume the receiver.

Before:

```pony
class Holder
  var f: Item iso = Item

  fun ref check(other: Item val): Bool =>
    f == other
```

After:

```pony
class Holder
  var f: Item iso = Item

  fun ref check(other: Item val): Bool =>
    f.eq(other)
```

The compiler previously accepted auto-recovered `ref` method calls on `iso!` and `trn!` receivers and auto-recovered `box` method calls on `iso!` receivers. The compiler now rejects these calls.
