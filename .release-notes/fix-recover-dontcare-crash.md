## Fix compiler crash on recover blocks with don't-care expressions

The compiler previously aborted with an assertion failure when compiling a `recover` block in statement position whose body ended with an untyped don't-care (`_`), a tuple assignment containing one, or a conditional branch ending with one (such as `recover _ = U32(1) end` or `recover (_, let a) = (U32(1), U32(2)) end`).

These `recover` blocks now compile. For a tuple assignment containing `_`, the compiler checks capability recovery for the other elements and reports an error when recovery is not valid.
