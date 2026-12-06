## Fix a crash on a lambda capture with no type and a literal value

`ponyc` crashed when a lambda capture had no type and its value was a literal or an expression whose type comes only from literals, such as `{()(d = 1) => d}`, `{()(d = (1, 2)) => d}` or `{()(d = [1; 2]): USize => d.size()}`. An array literal with an element type, such as `{()(d = [as U8: 1; 2]): USize => d.size()}`, also crashed.

Now a capture value with no type gets its type the same way a local does. `{()(d = [as U8: 1; 2]): USize => d.size()}` compiles. `{()(d = 1) => d}` and `{()(d = [1; 2]): USize => d.size()}` get the same "could not infer literal type, no valid types found" error as `let d = 1`. Give the capture a type, such as `{()(d: U8 = 1): U8 => d}`, to use a literal there.
