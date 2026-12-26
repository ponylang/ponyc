## Fix `_final` rejecting calls on capability unions of one concrete type

Previously, `ponyc` rejected calls and method `addressof` expressions inside `_final` when the receiver was a union whose members all had the same concrete type with different capabilities, such as `(C ref | C val)` or `(Box[U8] ref | Box[U8] val)`, even when the target method could not create actors or send messages.

Now `ponyc` accepts non-sending calls and method `addressof` expressions on capability unions of one concrete type (including through type aliases, viewpoints, type-parameter constraints, and `iftype` narrowings). Calls and `addressof` expressions targeting methods that can create actors or send messages, as well as unions with distinct concrete types, distinct type arguments, or abstract members, remain rejected.
